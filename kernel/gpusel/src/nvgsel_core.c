/* NVGSel core: see include/nvgsel_core.h. */
#include "nvgsel_core.h"

#include <string.h>

const char *nvgsel_why_name(enum nvgsel_why w)
{
    switch (w) {
    case NVGSEL_WHY_NONE: return "none";
    case NVGSEL_WHY_FORCED: return "forced";
    case NVGSEL_WHY_KEPT: return "kept";
    case NVGSEL_WHY_BOOT_DISPLAY: return "boot-display";
    case NVGSEL_WHY_MOST_HEADS: return "most-heads";
    case NVGSEL_WHY_DISCRETE: return "discrete";
    case NVGSEL_WHY_LOWEST_LOC: return "lowest-location";
    case NVGSEL_WHY_RECOVERY: return "recovery";
    case NVGSEL_WHY_ONLY: return "only";
    }
    return "?";
}

static int hexv(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int hexn(const char **p, unsigned maxd, unsigned *out)
{
    unsigned v = 0, n = 0;
    int d;

    while (n < maxd && (d = hexv(**p)) >= 0) { v = v * 16u + (unsigned)d; (*p)++; n++; }
    *out = v;
    return n ? 0 : -1;
}

int nvgsel_policy_parse(const char *s, struct nvgsel_policy *out)
{
    unsigned b, d, f;

    if (out == NULL) return -1;
    out->forced_pci = NVGSEL_NO_FORCE;
    out->prefer_integrated = 0;
    if (s == NULL || *s == 0 || strcmp(s, "auto") == 0 || strcmp(s, "discrete") == 0) return 0;
    if (strcmp(s, "integrated") == 0) { out->prefer_integrated = 1; return 0; }
    if (strncmp(s, "pci=", 4) == 0) s += 4;
    if (hexn(&s, 2, &b) || *s++ != ':' || hexn(&s, 2, &d) || *s++ != '.' || hexn(&s, 1, &f) || *s != 0 || d > 31 || f > 7)
        return -1;
    out->forced_pci = (b << 8) | (d << 3) | f;
    return 0;
}

void nvgsel_state_init(struct nvgsel_state *st)
{
    if (st == NULL) return;
    st->primary_pci = NVGSEL_NO_FORCE;
    st->challenger_pci = NVGSEL_NO_FORCE;
    st->challenger_n = 0;
}

/* auto-mode order: boot display, then most monitors, then discrete (or integrated by policy), then lowest location */
static int better(const struct nvgsel_gpu *a, const struct nvgsel_gpu *b, const struct nvgsel_policy *p, enum nvgsel_why *why)
{
    if (a->boot_display != b->boot_display) { *why = NVGSEL_WHY_BOOT_DISPLAY; return a->boot_display > b->boot_display; }
    if (a->heads_connected != b->heads_connected) { *why = NVGSEL_WHY_MOST_HEADS; return a->heads_connected > b->heads_connected; }
    if (a->integrated != b->integrated) {
        *why = NVGSEL_WHY_DISCRETE;
        return p->prefer_integrated ? a->integrated > b->integrated : a->integrated < b->integrated;
    }
    *why = NVGSEL_WHY_LOWEST_LOC;
    return a->pci_loc < b->pci_loc;
}

static int best_of(const struct nvgsel_gpu *g, unsigned n, const struct nvgsel_policy *p, int skip)
{
    int best = -1;
    enum nvgsel_why w;

    for (unsigned i = 0; i < n; i++) {
        if (!g[i].online || (int)i == skip) continue;
        if (best < 0 || better(&g[i], &g[best], p, &w)) best = (int)i;
    }
    return best;
}

static int best_auto(const struct nvgsel_gpu *g, unsigned n, const struct nvgsel_policy *p, enum nvgsel_why *why)
{
    int best = best_of(g, n, p, -1), rival;

    *why = NVGSEL_WHY_NONE;
    if (best < 0) return -1;
    rival = best_of(g, n, p, best);
    if (rival < 0) *why = NVGSEL_WHY_ONLY;
    else (void)better(&g[best], &g[rival], p, why);   /* the rule that separates it from the strongest rival */
    return best;
}

static int index_of_pci(const struct nvgsel_gpu *g, unsigned n, uint32_t pci)
{
    for (unsigned i = 0; i < n; i++) if (g[i].online && g[i].pci_loc == pci) return (int)i;
    return -1;
}

void nvgsel_evaluate(struct nvgsel_state *st, const struct nvgsel_gpu *g, unsigned n, const struct nvgsel_policy *pol,
                     struct nvgsel_result *r)
{
    struct nvgsel_policy defp = { NVGSEL_NO_FORCE, 0 };
    enum nvgsel_why why;
    int pick, prev = -1;

    memset(r, 0, sizeof(*r));
    r->primary = -1;
    if (n > NVGSEL_MAX_GPUS) n = NVGSEL_MAX_GPUS;
    if (pol == NULL) pol = &defp;
    r->n = (uint8_t)n;
    pick = (pol->forced_pci != NVGSEL_NO_FORCE) ? index_of_pci(g, n, pol->forced_pci) : -1;
    if (pick >= 0) {
        why = NVGSEL_WHY_FORCED;
        if (st) { st->primary_pci = g[pick].pci_loc; st->challenger_n = 0; st->challenger_pci = NVGSEL_NO_FORCE; }
    } else {
        pick = best_auto(g, n, pol, &why);       /* a forced GPU that is not online falls back to auto */
        if (st && pick >= 0 && st->primary_pci != NVGSEL_NO_FORCE) prev = index_of_pci(g, n, st->primary_pci);
        if (prev >= 0 && prev != pick) {
            int prev_dark = g[prev].heads_connected == 0, pick_lit = g[pick].heads_connected > 0;

            if (prev_dark && pick_lit) {         /* the primary has no monitor and another GPU has: do not wait */
                why = NVGSEL_WHY_RECOVERY;
                st->challenger_n = 0; st->challenger_pci = NVGSEL_NO_FORCE;
            } else {
                if (st->challenger_pci == g[pick].pci_loc) st->challenger_n++;
                else { st->challenger_pci = g[pick].pci_loc; st->challenger_n = 1; }
                if (st->challenger_n < NVGSEL_HOLD) { pick = prev; why = NVGSEL_WHY_KEPT; }
                else { st->challenger_n = 0; st->challenger_pci = NVGSEL_NO_FORCE; }
            }
        } else if (st) {
            st->challenger_n = 0; st->challenger_pci = NVGSEL_NO_FORCE;
        }
        if (st && pick >= 0) st->primary_pci = g[pick].pci_loc;
    }
    if (pick < 0) { if (st) st->primary_pci = NVGSEL_NO_FORCE; r->why = NVGSEL_WHY_NONE; }
    else { r->primary = pick; r->why = why; }
    /* listing order: primary, then the other online GPUs by boot display / monitors / discrete / location, offline last */
    unsigned k = 0;
    if (pick >= 0) r->order[k++] = (uint8_t)pick;
    for (unsigned pass = 0; pass < 2; pass++) {
        uint8_t used[NVGSEL_MAX_GPUS] = { 0 };

        for (unsigned j = 0; j < k; j++) used[r->order[j]] = 1;
        for (;;) {
            int bi = -1;
            for (unsigned i = 0; i < n; i++) {
                enum nvgsel_why w;
                if (used[i] || (pass == 0) != (g[i].online != 0)) continue;
                if (bi < 0 || better(&g[i], &g[bi], pol, &w)) bi = (int)i;
            }
            if (bi < 0) break;
            used[bi] = 1;
            r->order[k++] = (uint8_t)bi;
        }
    }
    for (unsigned i = 0; i < n; i++) {
        r->headless[i] = g[i].heads_connected == 0;
        r->low_power[i] = g[i].integrated;
    }
}

int nvgsel_resolve(const struct nvgsel_gpu *g, const struct nvgsel_result *r, enum nvgsel_req_kind k, uint64_t id)
{
    int p = r->primary;

    if (p < 0) return -1;
    switch (k) {
    case NVGSEL_REQ_DEFAULT: return p;
    case NVGSEL_REQ_LOW_POWER:
        for (unsigned j = 0; j < r->n; j++) if (g[r->order[j]].online && g[r->order[j]].integrated) return r->order[j];
        return p;
    case NVGSEL_REQ_HIGH_PERF:
        for (unsigned j = 0; j < r->n; j++) if (g[r->order[j]].online && !g[r->order[j]].integrated) return r->order[j];
        return p;
    case NVGSEL_REQ_ID:
        for (unsigned j = 0; j < r->n; j++) if (g[j].online && g[j].id == id) return (int)j;
        return -1;
    case NVGSEL_REQ_NOT_HEADLESS:
        for (unsigned j = 0; j < r->n; j++) if (g[r->order[j]].online && g[r->order[j]].heads_connected) return r->order[j];
        return p;
    }
    return -1;
}

void nvgsel_log_init(struct nvgsel_log *l)
{
    if (l) memset(l, 0, sizeof(*l));
}

void nvgsel_log_add(struct nvgsel_log *l, uint32_t pid, const char *proc, enum nvgsel_req_kind k, const struct nvgsel_gpu *granted)
{
    struct nvgsel_log_entry *e;

    if (l == NULL) return;
    e = &l->e[l->seq % NVGSEL_LOG_N];
    memset(e, 0, sizeof(*e));
    e->seq = ++l->seq;
    e->pid = pid;
    e->kind = (uint8_t)k;
    e->granted_ours = granted ? (granted->ours ? 1 : 0) : 2;
    e->granted_id = granted ? granted->id : 0;
    if (proc) { strncpy(e->proc, proc, sizeof(e->proc) - 1); }
}

static size_t put(char *b, size_t n, size_t at, const char *s)
{
    while (*s && at + 1 < n) b[at++] = *s++;
    return at;
}

static size_t put_u(char *b, size_t n, size_t at, unsigned long long v, unsigned base)
{
    char t[24];
    unsigned k = 0;

    do { t[k++] = "0123456789abcdef"[v % base]; v /= base; } while (v && k < sizeof(t));
    while (k && at + 1 < n) b[at++] = t[--k];
    return at;
}

size_t nvgsel_log_describe(const struct nvgsel_log *l, unsigned max, char *buf, size_t n)
{
    static const char *const kn[] = { "default", "low-power", "high-perf", "id", "not-headless" };
    size_t at = 0;
    unsigned have, i;

    if (buf == NULL || n == 0) return 0;
    have = l ? (l->seq < NVGSEL_LOG_N ? l->seq : NVGSEL_LOG_N) : 0;
    if (max > have) max = have;
    for (i = 0; i < max; i++) {
        const struct nvgsel_log_entry *e = &l->e[(l->seq - 1u - i) % NVGSEL_LOG_N];

        if (i) at = put(buf, n, at, ";");
        at = put_u(buf, n, at, e->pid, 10);
        at = put(buf, n, at, ":");
        at = put(buf, n, at, e->proc);
        at = put(buf, n, at, ":");
        at = put(buf, n, at, e->kind < 5 ? kn[e->kind] : "?");
        at = put(buf, n, at, ">");
        if (e->granted_ours == 2) at = put(buf, n, at, "none");
        else {
            at = put(buf, n, at, "0x");
            at = put_u(buf, n, at, e->granted_id, 16);
            at = put(buf, n, at, e->granted_ours ? "/ours" : "/other");
        }
    }
    buf[at] = 0;
    return at;
}

size_t nvgsel_describe(const struct nvgsel_gpu *g, const struct nvgsel_result *r, char *buf, size_t n)
{
    size_t at = 0;

    if (buf == NULL || n == 0) return 0;
    at = put(buf, n, at, "primary=");
    if (r->primary < 0) at = put(buf, n, at, "none");
    else { at = put(buf, n, at, "0x"); at = put_u(buf, n, at, g[r->primary].id, 16); }
    at = put(buf, n, at, "(");
    at = put(buf, n, at, nvgsel_why_name(r->why));
    at = put(buf, n, at, ")");
    for (unsigned j = 0; j < r->n; j++) {
        unsigned i = r->order[j];

        at = put(buf, n, at, " 0x");
        at = put_u(buf, n, at, g[i].id, 16);
        at = put(buf, n, at, !g[i].online ? ":offline" : (int)i == r->primary ? ":primary" : ":secondary");
        if (g[i].online) at = put(buf, n, at, r->headless[i] ? ",headless" : ",screen");
        if (g[i].integrated) at = put(buf, n, at, ",integrated");
        if (g[i].removable) at = put(buf, n, at, ",removable");
    }
    buf[at] = 0;
    return at;
}
