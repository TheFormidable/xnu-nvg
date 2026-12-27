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

struct nvga_layout_result {
    NvLayoutState state;      // kNvLayoutOk or kNvLayoutRefused, nothing else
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
                                               const char *osRelease)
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

    r->state = (t->sizeBad || t->absent || !t->classes) ? kNvLayoutRefused : kNvLayoutOk;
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
// the verdict text of this boot ("not run" before the first probe), for the accelerator's own property at start
const char *layout_text();
}
