/*
 * SPDX-License-Identifier: GPL-3.0-only
 * Reused from the reference driver kexts/NVRM/accel/nvaccel_layout.h (reference-driver 7ae653db), written in this project
 * (567555d4, 291404e9, 77177198, b99af8af); the reference driver's copy carries the repository's boilerplate header. Only the pure
 * part: how the accelerator reads the family's vtable lengths and why a length is reported and never refuses (the
 * reference driver's header comment, kept below). NVGAccelerator's kernel part is kext/nvga_layout.cpp. One change from the reference driver:
 * nvaccelVtReport reads each table again for the line instead of keeping 64 results on the kernel stack (512 bytes in
 * probe's frame); the tables are constant data, so both readings agree.
 */

/* From the reference driver's header comment (nvaccel_layout.h), what a vtable length means:
 *   A vtable that reads LONGER is REPORTED and refuses nothing. "Longer" means that the word after the last expected
 *   slot is not null. clang writes a null word behind every vtable it compiles for a kext, but these tables were
 *   placed by the tool that builds Apple's kernel collection, and nothing this kext can ask says what follows their
 *   last slot there; a refusal on that reading could remove acceleration from a macOS that is fine.
 *   A vtable that reads SHORTER is also REPORTED and refuses nothing: on this machine it cannot be told apart from a
 *   false alarm. Only a class size refuses.
 * (In NVGAccelerator the build itself is pinned too: probe() declines any macOS but the table's, nvga_gate.cpp.) */
#ifndef NVACCEL_VT_REPORT_H
#define NVACCEL_VT_REPORT_H

#include "nvrm_layout_pure.h"

/* ---- pure part: what the vtable lengths say, and which tables may reach the verdict. It needs only the pure part of
        nvrm_layout.h and calls nothing in the kernel, so the host test compiles and runs it
        (tools/test_layout_guard_accel.py). ---- */

struct NvaccelVtReport {
    unsigned calibrated;            /* 1: IOService read exactly its expected length, so the other tables were read */
    unsigned compared;              /* tables read (not counting IOService) */
    unsigned shorter, longer;       /* of those: ended before the expected count / went on after it */
    char text[768];                 /* the line: the property "nvaccel-layout-vtables" and the log */
};

/* "IOGraphicsAccelerator2 350/350": the virtual functions this macOS has / the ones the driver was compiled with.
   ">350" is "more than 350": the reading stops at the first entry past the expected end. */
static inline void nvaccelVtPair(NvLayoutOut *o, const NvLayoutVt *vt, int r, int endsAt)
{
    nvLayoutPutS(o, vt->name ? vt->name : "?");
    if (r == 2) { nvLayoutPutS(o, " not readable"); return; }
    nvLayoutPutS(o, r == 1 ? " >" : " ");
    nvLayoutPutN(o, (unsigned)(r == 1 ? vt->built : endsAt), 10);
    nvLayoutPutS(o, "/");
    nvLayoutPutN(o, (unsigned)vt->built, 10);
}

/* Read the lengths, write the line, and copy into mayRefuse (room for cap entries) the tables that may reach the
 * verdict: those that read the SAME length. A table that reads shorter or longer, or that cannot be read, is never
 * copied, so a vtable length never refuses -- only a class size does (see the header comment).
 * When IOService does not read exactly its expected length, no other table is read and nothing is copied.
 * Returns the number of entries copied. Each table is read twice here (counts, then the line) and the evaluation reads
 * the copied ones again: constant data, so every reading sees the same.
 * The line starts with "same:", "differ:" or "not compared:". None of them is a state word of nvLayoutText(), so a
 * reader that takes this line for a verdict reads "not run" and carries on. */
static inline unsigned nvaccelVtReport(NvaccelVtReport *rep, const NvLayoutVt *ioService, const NvLayoutVt *vts,
                                       unsigned nVts, NvLayoutVt *mayRefuse, unsigned cap)
{
    NvLayoutOut o = { rep->text, (unsigned)sizeof rep->text, 0 };
    int endsAt = 0;
    unsigned n = 0;
    rep->calibrated = rep->compared = rep->shorter = rep->longer = 0;
    rep->text[0] = 0;
    if (!ioService || !vts || !nVts) { nvLayoutPutS(&o, "not compared: no table"); return 0; }
    const int cal = nvLayoutVtCmp(ioService->slots, ioService->built, &endsAt);
    if (cal != 0) {
        nvLayoutPutS(&o, "not compared: ");
        nvaccelVtPair(&o, ioService, cal, endsAt);
        nvLayoutPutS(&o, " (virtual functions: this macOS/the driver)");
        return 0;
    }
    rep->calibrated = 1;
    const unsigned m = nVts < 64 ? nVts : 64;
    for (unsigned i = 0; i < m; i++) {
        int ends;
        const int r = nvLayoutVtCmp(vts[i].slots, vts[i].built, &ends);
        if (r == 2) continue;
        rep->compared++;
        if (r < 0) rep->shorter++;
        if (r > 0) rep->longer++;
        if (r == 0 && mayRefuse && n < cap) mayRefuse[n++] = vts[i];
    }
    nvLayoutPutS(&o, !rep->compared ? "not compared: " : (rep->shorter || rep->longer) ? "differ: " : "same: ");
    for (unsigned i = 0; i < m; i++) {
        int ends;
        const int r = nvLayoutVtCmp(vts[i].slots, vts[i].built, &ends);
        if (i) nvLayoutPutS(&o, ", ");
        nvaccelVtPair(&o, &vts[i], r, ends);
    }
    nvLayoutPutS(&o, " (virtual functions: this macOS/the driver)");
    if (rep->longer) nvLayoutPutS(&o, "; longer: reported only, not a reason to refuse");
    if (rep->shorter) nvLayoutPutS(&o, "; shorter: reported only, not a reason to refuse");
    return n;
}

#endif
