/* The resolved words of air2nvvm's type records computed from the pipeline layout, without a GLVC of the driver's
 * own (the path without SPIR-V). C twin of tools/resolve_layout.py, shared by the interposer and the CPU test.
 *
 * Rules: lines "<class> <model> <kind> <flags> <w1> <desc> <word> <rule> [a [b]]" written by
 * tools/derive_resolved.py --no-lower --c-rules (all numbers hex except model/word/w1; kind 0 set, 1 set 2, 2 push or
 * unbound; desc ffffffff when the record has no layout entry). Rule: const v | layout j | layout+ j c | recword m c.
 * The context of a record is (class = w2 & 0xffff, execution model, kind, flags = w2 >> 16, w1, word 1 of its
 * binding's layout entry). Open rules are not written: a bound record without a rule for one of its resolved words
 * is an error, and nothing is guessed. Composite member counts and array lengths (w26 when w1 is 1 or 2) stay ours.
 *
 * Layout: per set, the binding entries of 0x90 bytes as the ICD passes them to GLVLowerToNVVMIR (in+0x48; only the
 * first 36 u32 of each are used). */
#ifndef LAYOUT_RESOLVE_H
#define LAYOUT_RESOLVE_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LR_FF 0xffffffffu
enum { LR_CONST, LR_LAYOUT, LR_LAYOUT_PLUS, LR_RECWORD };
struct lr_rule { uint32_t cls, model, kind, flags, w1, desc, word, op, a, b; };
struct lr_rules { struct lr_rule *r; size_t n; };
struct lr_layout { uint32_t nsets; uint32_t count[32]; const uint32_t *entries[32]; };  /* entry stride 36 u32 */

static const unsigned lr_words[] = { 3, 26, 27, 28, 29, 31, 38, 39, 40, 41, 42, 43, 44 };

static int lr_load(const char *path, struct lr_rules *rs) {
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    char line[256], op[16];
    while (fgets(line, sizeof line, f)) {
        struct lr_rule r = {0};
        if (line[0] == '#') continue;
        int k = sscanf(line, "%x %u %u %x %u %x %u %15s %x %x", &r.cls, &r.model, &r.kind, &r.flags, &r.w1, &r.desc, &r.word, op, &r.a, &r.b);
        if (k < 9) continue;
        if (!strcmp(op, "const")) r.op = LR_CONST;
        else if (!strcmp(op, "layout")) r.op = LR_LAYOUT;
        else if (!strcmp(op, "layout+") && k == 10) r.op = LR_LAYOUT_PLUS;
        else if (!strcmp(op, "recword") && k == 10) r.op = LR_RECWORD;
        else continue;
        if ((r.op == LR_LAYOUT || r.op == LR_LAYOUT_PLUS) && r.a >= 36) continue;
        if (r.op == LR_RECWORD && r.a >= 66) continue;
        struct lr_rule *g = realloc(rs->r, (rs->n + 1) * sizeof *g);
        if (!g) { fclose(f); return -1; }
        rs->r = g; rs->r[rs->n++] = r;
    }
    fclose(f);
    return 0;
}

static const uint32_t *lr_entry(const struct lr_layout *l, uint32_t set, uint32_t binding) {
    if (set >= l->nsets || set >= 32 || !l->entries[set] || binding >= l->count[set]) return NULL;
    const uint32_t *e = l->entries[set] + 36u * binding;
    for (unsigned i = 0; i < 36; i++) if (e[i]) return e;
    return NULL;  /* an all-zero entry is a binding the layout does not have */
}

static int lr_bound(const uint32_t *w) {
    uint32_t c = w[2] & 0xffff;
    return c == 0x2010 || c == 0x2200 || (w[12] != LR_FF && w[21] != LR_FF);
}

/* recs: n type records of 66 u32, patched in place. Returns the number of words set, or -1 with a note. */
static int lr_resolve(uint32_t *recs, uint32_t n, uint32_t model, const struct lr_layout *l, const struct lr_rules *rs,
                      char *note, size_t cap) {
    int set = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t *w = recs + 66u * i, nw[66];
        int bound = lr_bound(w);
        const uint32_t *e = w[21] != LR_FF ? lr_entry(l, w[21], w[12]) : NULL;
        if (w[21] != LR_FF && w[12] != LR_FF && !e) {
            snprintf(note, cap, "record %u: set %u binding %u is not in the pipeline layout", i, w[21], w[12]);
            return -1;
        }
        uint32_t kind = w[21] == 2 ? 1 : w[21] == LR_FF ? 2 : 0, desc = e ? e[1] : LR_FF;
        memcpy(nw, w, sizeof nw);
        for (unsigned q = 0; q < sizeof lr_words / sizeof *lr_words; q++) {
            unsigned k = lr_words[q];
            if (k == 26 && (w[1] == 1 || w[1] == 2)) continue;
            const struct lr_rule *r = NULL;
            for (size_t j = 0; j < rs->n && !r; j++) {
                const struct lr_rule *x = &rs->r[j];
                if (x->word == k && x->cls == (w[2] & 0xffff) && x->model == model && x->kind == kind &&
                    x->flags == (w[2] >> 16) && x->w1 == w[1] && x->desc == desc) r = x;
            }
            if (!r) {
                if (!bound) continue;  /* unbound records (threadgroup arrays, variables) without a rule keep it */
                snprintf(note, cap, "record %u class 0x%x set %d binding %d w%u: no rule for this context", i, w[2] & 0xffff,
                         (int)w[21], (int)w[12], k);
                return -1;
            }
            switch (r->op) {
            case LR_CONST: nw[k] = r->a; break;
            case LR_LAYOUT: if (!e) goto nolayout; nw[k] = e[r->a]; break;
            case LR_LAYOUT_PLUS: if (!e) goto nolayout; nw[k] = e[r->a] + r->b; break;
            case LR_RECWORD: nw[k] = w[r->a] + r->b; break;
            }
            continue;
        nolayout:
            snprintf(note, cap, "record %u w%u: rule needs a layout entry", i, k);
            return -1;
        }
        for (unsigned k = 0; k < 66; k++) set += nw[k] != w[k];
        memcpy(w, nw, sizeof nw);
    }
    return set;
}
#endif
