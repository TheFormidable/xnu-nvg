// SPDX-License-Identifier: GPL-3.0-only
// NVGAccelerator, A6: the layout guard. Does the running kernel lay out the family's classes the way NVGA's generated
// layer (kext/gen, from interop/iofam2-<build>.json) says? 2508c38b:docs/historico/diseno/NVGA-A6-publicacion.md §2.
//
// probe() asks before it attaches (nvga_gate.cpp), right after the boot-arg gates and before the build gate, so that a
// K1 boot always says what it found ("nvga-layout" on the PCI device) even on a macOS that is not the table's.
//
// The comparisons are the reference driver's (reuse/nvrm_layout_pure.h and reuse/nvaccel_vt_report.h, written in this project). The
// rules are NVGA's, and stricter than the reference driver's, because NVGA's layer was generated for exactly one build (D-A2: never
// load an assumed layout) and there is no opt-out:
//   a class size that differs        REFUSES   (NVGA's fields would land on Apple's, and its raw offsets too)
//   a class of the table not found   REFUSES   (the reference driver only counted it; for NVGA it is a class it cannot check)
//   no class could be compared       REFUSES   (the reference driver said "unknown" and carried on)
//   a base whose name differs        reported  (as in the reference driver: the sizes already decide)
//   a vtable that reads shorter      reported  (as in the reference driver: the reading cannot be told from a false alarm; see the
//   or longer                                   reference driver's comment in nvaccel_vt_report.h; check_vtable_obj.py proves the
//                                               slot order offline, and the build gate pins the build)
// This header is pure (no kernel include, no kernel call): host/test_nvga_layout.cpp runs it with sizes that differ.
#pragma once
#include "../reuse/nvaccel_vt_report.h"   // the reference driver's comparisons, written in this project

// What this build was compiled for: X(class, base, size, slots) of NVGA_IOFAM_LAYOUT_ROWS (kext/gen).
struct nvga_layout_row {
    const char *name, *super;
    unsigned size;
    int slots;
};

// One exported slot of a family vtable: Y(vtable, slot, symbol) of NVGA_IOFAM_SLOT_ROWS. vt counts in
// NVGA_IOFAM_LAYOUT_VTABLES (0 is IOService), sym in NVGA_IOFAM_SLOT_SYMS.
struct nvga_layout_slot {
    unsigned short vt, slot, sym;
};

struct nvga_layout_slots {
    unsigned compared;        // slots read and compared (0: the slots could not be checked)
    unsigned bad;             // of those, the running family holds another function
    unsigned first;           // index in the rows of the first one that differs, when bad
};

// Each row's slot of the running vtable against the address the kernel gave the table's symbol. tables[i] is the
// vtable i from its slot 0, expect[i] the address of symbol i. IOService's rows are the calibration: unless every one
// of them matches, this way of reading is not to be believed and nothing else is compared (compared == 0).
static inline void nvga_layout_compare_slots(struct nvga_layout_slots *out, const struct nvga_layout_slot *rows,
                                             unsigned n_rows, const NvLayoutVt *tables, unsigned n_tables,
                                             const void *const *expect)
{
    out->compared = out->bad = out->first = 0;
    for (unsigned i = 0; i < n_rows; i++) {   // calibration first: the rows are in vtable order
        const struct nvga_layout_slot *w = &rows[i];
        if (w->vt >= n_tables || !tables[w->vt].slots || (int) w->slot >= tables[w->vt].built)
            continue;
        const bool same = tables[w->vt].slots[w->slot] == expect[w->sym];
        if (w->vt == 0 && !same) {
            out->compared = out->bad = 0;
            return;
        }
        if (!same) {
            if (!out->bad) out->first = i;
            out->bad++;
        }
        out->compared++;
    }
}

// What the slot comparison needs; tables are IOService and then the family bases, in one array.
struct nvga_layout_check {
    const struct nvga_layout_slot *rows;
    unsigned n_rows;
    const NvLayoutVt *tables;
    unsigned n_tables;
    const void *const *expect;       // by symbol index
    const char *const *names;        // by symbol index, for the refusal
};

// The bytes of Apple's code that show a raw offset NVGA uses: Y(function, window, bytes, length, what) of
// NVGA_WITNESS_ROWS (kext/gen/witness_<build>.h, tools/gen_witness.py).
struct nvga_witness {
    unsigned short fn, window;       // which function, and how many of its bytes hold the needed ones
    const char *need;
    unsigned short len;
    const char *what;
};

// nullptr when every witness is in its function; else the first one that is not. fns[i] is the address the kernel gave
// function i. Nothing outside [fn, fn + window) is read.
static inline const char *nvga_witness_missing(const struct nvga_witness *rows, unsigned n_rows,
                                               const unsigned char *const *fns)
{
    for (unsigned i = 0; i < n_rows; i++) {
        const struct nvga_witness *w = &rows[i];
        const unsigned char *f = fns[w->fn];
        bool found = false;
        for (unsigned at = 0; f && w->len && at + w->len <= w->window && !found; at++) {
            unsigned j = 0;
            while (j < w->len && f[at + j] == (unsigned char) w->need[j])
                j++;
            found = j == w->len;
        }
        if (!found)
            return w->what;
    }
    return nullptr;
}

struct nvga_layout_result {
    NvLayoutState state;      // kNvLayoutOk or kNvLayoutRefused, nothing else
    struct nvga_layout_slots slots;
    bool verified;            // every class size, vtable length and exported slot was compared and is the table's
    NvLayoutTally tally;      // the reference driver's counts (absent, sizeBad, superDiff; vtables = tables that read the same length)
    NvaccelVtReport vt;       // the vtable lengths, reported only
    const char *first_absent; // the first class of the table the kernel did not register
    char text[240];           // "nvga-layout": starts with "ok:" or "refused:" (nvLayoutTextState reads it back)
};

// The verdict from the rows, what the kernel registered for each (seen[i] for rows[i]) and the vtables, as described
// above. ioService/vts as nvaccelVtReport takes them (vts may be empty). osBuild/osRelease only go into the text.
static inline NvLayoutState nvga_layout_decide(struct nvga_layout_result *r, const struct nvga_layout_row *rows,
                                               const NvLayoutSeen *seen, unsigned n_rows, const NvLayoutVt *ioService,
                                               const NvLayoutVt *vts, unsigned n_vts, const char *osBuild,
                                               const char *osRelease,
                                               const struct nvga_layout_check *check = nullptr)
{
    NvLayoutTally *t = &r->tally;
    nvLayoutTallyInit(t);
    r->first_absent = nullptr;
    for (unsigned i = 0; rows && seen && i < n_rows; i++) {
        const NvLayoutRow row = { rows[i].name, rows[i].super, rows[i].size };
        if (!seen[i].present && !r->first_absent)
            r->first_absent = rows[i].name;
        nvLayoutRow(&row, &seen[i], t);
    }
    // the tables that read the same length are counted as compared; none of them can refuse (see above)
    NvLayoutVt same[64];
    t->vtables = nvaccelVtReport(&r->vt, ioService, vts, n_vts, same, 64);
    t->calibrated = r->vt.calibrated;
    t->vtBad = 0;

    r->slots.compared = r->slots.bad = r->slots.first = 0;
    if (check && r->vt.calibrated)   // IOService read its length: its slots decide whether the family's are compared
        nvga_layout_compare_slots(&r->slots, check->rows, check->n_rows, check->tables, check->n_tables,
                                  check->expect);
    const bool lengths = !r->vt.shorter && !r->vt.longer && r->vt.compared == n_vts;

    r->state = (t->sizeBad || t->absent || !t->classes) ? kNvLayoutRefused : kNvLayoutOk;
    // Another function in a slot, or (once this way of reading has proved itself on the slots) a table of another length:
    // the running family is not the table's, whatever its class sizes say.
    const bool other_slots = r->slots.compared && (r->slots.bad || !lengths);
    r->verified = r->state == kNvLayoutOk && r->slots.compared && !r->slots.bad && lengths;
    if (r->state == kNvLayoutOk && other_slots) {
        r->state = kNvLayoutRefused;
        NvLayoutOut o = { r->text, (unsigned) sizeof r->text, 0 };
        r->text[0] = 0;
        nvLayoutPutS(&o, "refused: ");
        if (r->slots.bad) {
            const struct nvga_layout_slot *w = &check->rows[r->slots.first];
            nvLayoutPutS(&o, check->tables[w->vt].name);
            nvLayoutPutS(&o, " slot ");
            nvLayoutPutN(&o, w->slot, 10);
            nvLayoutPutS(&o, " is not ");
            nvLayoutPutS(&o, check->names[w->sym]);
            nvLayoutPutS(&o, " (");
            nvLayoutPutN(&o, r->slots.bad, 10);
            nvLayoutPutS(&o, " of ");
            nvLayoutPutN(&o, r->slots.compared, 10);
            nvLayoutPutS(&o, " slots differ)");
        } else {
            nvLayoutPutS(&o, "a family vtable has another length (nvga-layout-vtables)");
        }
        if (osBuild && osBuild[0]) {
            nvLayoutPutS(&o, "; macOS ");
            nvLayoutPutS(&o, osBuild);
        }
        return r->state;
    }
    if (r->state == kNvLayoutOk || t->sizeBad) {   // the reference driver's text: "ok: ..." or "refused: <class> is ... bytes ..."
        nvLayoutText(r->text, sizeof r->text, r->state, t, osBuild, osRelease);
        if (r->state == kNvLayoutRefused && t->absent) {
            NvLayoutOut o = { r->text, (unsigned) sizeof r->text, 0 };
            while (o.at + 1 < o.cap && r->text[o.at]) o.at++;
            nvLayoutPutS(&o, "; first not registered: ");
            nvLayoutPutS(&o, r->first_absent);
        }
        return r->state;
    }
    NvLayoutOut o = { r->text, (unsigned) sizeof r->text, 0 };
    r->text[0] = 0;
    if (!t->classes && !t->absent) {
        nvLayoutPutS(&o, "refused: no class to compare");
    } else {
        nvLayoutPutS(&o, "refused: ");
        nvLayoutPutS(&o, r->first_absent ? r->first_absent : "?");
        nvLayoutPutS(&o, " is not registered in this macOS (");
        nvLayoutPutN(&o, t->absent, 10);
        nvLayoutPutS(&o, " of ");
        nvLayoutPutN(&o, t->absent + t->classes, 10);
        nvLayoutPutS(&o, " classes not registered)");
    }
    if ((osBuild && osBuild[0]) || (osRelease && osRelease[0])) {
        nvLayoutPutS(&o, "; macOS ");
        nvLayoutPutS(&o, osBuild && osBuild[0] ? osBuild : "?");
        if (osRelease && osRelease[0]) {
            nvLayoutPutS(&o, " (Darwin ");
            nvLayoutPutS(&o, osRelease);
            nvLayoutPutS(&o, ")");
        }
    }
    return r->state;
}

// Kernel side (kext/nvga_layout.cpp). Thread context with no lock held (a probe). Reads the class registry and the
// family's vtables once per boot, publishes "nvga-layout" and "nvga-layout-vtables" on the provider (the PCI device:
// NVGA has no instance yet when it refuses) and logs one line. false: refused, probe() returns NULL.
class IOService;
namespace nvgak {
bool layout_allows(IOService *provider);
// After layout_allows: nullptr when everything NVGA takes from the table was compared with the running kernel (class
// sizes, vtable slots and every raw offset's witness), so another build than the table's may load; else why not.
const char *layout_unproven();
// the verdict text of this boot ("not run" before the first probe), for the accelerator's own property at start
const char *layout_text();
}
