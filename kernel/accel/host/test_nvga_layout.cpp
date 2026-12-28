/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGA A6: the layout guard's rules (kext/nvga_layout.h) on the rows the generated layer carries for its build
   (NVGA_IOFAM_LAYOUT_ROWS / _VTABLES of kext/gen), with sizes that differ, classes that are missing and vtables of every
   length. Run by kernel/accel/host/run_host.sh. Every group has a control that shows the check can come out the other
   way. A wrong "ok" here is a panic on a macOS update; a wrong "refused" is an accelerator that never attaches. */
#define NVGA_HOST_STUBS 1
#include "gen/iofam2_25G342.h"
#include "nvga_layout.h"
#include <stdio.h>
#include <string.h>

static int fails;
#define T(name, cond) do { if (!(cond)) { printf("FAIL %s\n", name); fails++; } else printf("ok   %s\n", name); } while (0)

#define ROW(c, b, s, n) { #c, #b, s, n },
static const nvga_layout_row rows[] = { NVGA_IOFAM_LAYOUT_ROWS(ROW) };
static const unsigned N = sizeof rows / sizeof rows[0];

/* what the kernel of the table's build registers: every row, its size and its base */
static void as_built(NvLayoutSeen *seen)
{
    for (unsigned i = 0; i < N; i++)
        seen[i] = { true, rows[i].size, rows[i].super };
}

/* a kernel vtable: n slots and a null word, as the kernel collection lays them out (fake function words) */
static const void *const fn = &fn;
struct fake_vt { const void *w[2 + 400]; };
static void make_vt(fake_vt *v, int n, bool longer)
{
    for (int i = 0; i < 2 + 400; i++) v->w[i] = nullptr;
    for (int i = 0; i < n && i < 399; i++) v->w[2 + i] = fn;
    if (longer) v->w[2 + n] = fn;
}

#define VTN(c, sym, n) n,
#define VTNAME(c, sym, n) #c,
static const int vt_slots[] = { NVGA_IOFAM_LAYOUT_VTABLES(VTN) };
static const char *const vt_names[] = { NVGA_IOFAM_LAYOUT_VTABLES(VTNAME) };
static const unsigned NV = sizeof vt_slots / sizeof vt_slots[0];
static fake_vt tables[64];

/* IOService first (calibration), then the family bases, each read as `delta` slots longer/shorter for table `which` */
static unsigned make_vts(NvLayoutVt *ioService, NvLayoutVt *vts, int which, int delta)
{
    for (unsigned i = 0; i < NV; i++) {
        int n = vt_slots[i];
        bool longer = false;
        if ((int) i == which) {
            if (delta < 0) n += delta;
            else if (delta > 0) longer = true;
        }
        make_vt(&tables[i], n, longer);
    }
    *ioService = { vt_names[0], tables[0].w + 2, vt_slots[0] };
    for (unsigned i = 1; i < NV; i++)
        vts[i - 1] = { vt_names[i], tables[i].w + 2, vt_slots[i] };
    return NV - 1;
}

static const char *ROW_NAMES_EXPECTED[] = {
    "IOService", "IOUserClient", "IOAccelerator", "IOGraphicsAccelerator2", "IOAccelResource2",
    "IOAccelLegacySurface", "IOAccel2DContext2", "IOAccelCommandQueue",
};

int main(void)
{
    NvLayoutSeen seen[64];
    NvLayoutVt ioService, vts[64];
    nvga_layout_result r;

    /* the table */
    bool found = true;
    for (const char *want : ROW_NAMES_EXPECTED) {
        bool f = false;
        for (unsigned i = 0; i < N; i++) f = f || !strcmp(rows[i].name, want);
        found = found && f;
    }
    T("the generated rows cover the roots NVGA subclasses through and the classes it subclasses", N == 27 && found);
    T("the generated vtables are IOService and the 17 family bases", NV == 18 && !strcmp(vt_names[0], "IOService"));
    bool sizes = true;
    for (unsigned i = 0; i < N; i++) sizes = sizes && rows[i].size >= 0x10 && rows[i].size < 0x10000 && rows[i].slots > 0;
    T("every row has a size and a slot count", sizes);

    /* the build the table was read from */
    as_built(seen);
    unsigned nv = make_vts(&ioService, vts, -1, 0);
    T("the table's own kernel: ok", nvga_layout_decide(&r, rows, seen, N, &ioService, vts, nv, "25G342", "25.7.0") == kNvLayoutOk);
    T("its text", !strcmp(r.text, "ok: 27 classes, 17 vtables; macOS 25G342 (Darwin 25.7.0)"));
    T("its text reads back as ok", nvLayoutTextState(r.text) == kNvLayoutOk);
    T("its vtable line", !strncmp(r.vt.text, "same: IOGraphicsAccelerator2 350/350, ", 38) &&
                         strstr(r.vt.text, "IOAccelCommandQueue 337/337 (virtual functions: this macOS/the driver)") != nullptr);

    /* every class, one size at a time */
    unsigned grew_refused = 0, shrank_refused = 0, named = 0;
    for (unsigned i = 0; i < N; i++) {
        as_built(seen);
        seen[i].size = rows[i].size + 8;
        if (nvga_layout_decide(&r, rows, seen, N, &ioService, vts, nv, "25G999", "25.8.0") == kNvLayoutRefused) grew_refused++;
        char want[160];
        snprintf(want, sizeof want, "refused: %s is 0x%x bytes in this macOS, 0x%x in the driver", rows[i].name,
                 rows[i].size + 8, rows[i].size);
        if (!strncmp(r.text, want, strlen(want)) && nvLayoutTextRefused(r.text)) named++;
        seen[i].size = rows[i].size - 8;
        if (nvga_layout_decide(&r, rows, seen, N, &ioService, vts, nv, "25G999", "25.8.0") == kNvLayoutRefused) shrank_refused++;
    }
    T("each of the 27 classes that grew refuses", grew_refused == N);
    T("each of the 27 classes that shrank refuses", shrank_refused == N);
    T("and the text names that class and both sizes", named == N);
    as_built(seen);
    seen[3].size += 0x10;
    seen[20].size += 0x10;
    nvga_layout_decide(&r, rows, seen, N, &ioService, vts, nv, "25G999", "25.8.0");
    T("two classes that differ: the first is named, both are counted", r.tally.sizeBad == 2 &&
      strstr(r.text, rows[3].name) && strstr(r.text, "(2 sizes, 0 vtables differ of 27, 17)"));

    /* classes the kernel does not register */
    unsigned absent_refused = 0;
    for (unsigned i = 0; i < N; i++) {
        as_built(seen);
        seen[i] = { false, 0, nullptr };
        if (nvga_layout_decide(&r, rows, seen, N, &ioService, vts, nv, "25G999", "25.8.0") == kNvLayoutRefused &&
            r.first_absent == rows[i].name)
            absent_refused++;
    }
    T("each class the kernel does not register refuses", absent_refused == N);
    T("its text", !strcmp(r.text, "refused: IOAccelCommandQueue is not registered in this macOS (1 of 27 classes not "
                                  "registered); macOS 25G999 (Darwin 25.8.0)"));
    T("and reads back as refused", nvLayoutTextRefused(r.text));
    as_built(seen);
    seen[5] = { false, 0, nullptr };
    seen[7].size += 8;
    nvga_layout_decide(&r, rows, seen, N, &ioService, vts, nv, "25G999", "25.8.0");
    T("a size and a missing class: the size is named first, the missing class added", r.state == kNvLayoutRefused &&
      !strncmp(r.text, "refused: ", 9) && strstr(r.text, rows[7].name) &&
      strstr(r.text, "; first not registered: ") && strstr(r.text, rows[5].name));
    {
        NvLayoutTally t;
        nvLayoutTallyInit(&t);
        as_built(seen);
        seen[4] = { false, 0, nullptr };
        for (unsigned i = 0; i < N; i++) {
            const NvLayoutRow row = { rows[i].name, rows[i].super, rows[i].size };
            nvLayoutRow(&row, &seen[i], &t);
        }
        T("control: the reference driver's own verdict lets a missing class through; NVGA's does not",
          nvLayoutVerdict(&t, false) == kNvLayoutOk &&
          nvga_layout_decide(&r, rows, seen, N, &ioService, vts, nv, "", "") == kNvLayoutRefused);
    }
    for (unsigned i = 0; i < N; i++) seen[i] = { false, 0, nullptr };
    T("nothing registered: refused, not unknown", nvga_layout_decide(&r, rows, seen, N, &ioService, vts, nv, "", "") ==
      kNvLayoutRefused && nvLayoutTextRefused(r.text));
    T("no rows at all: refused", nvga_layout_decide(&r, rows, seen, 0, &ioService, vts, nv, "", "") == kNvLayoutRefused &&
      !strcmp(r.text, "refused: no class to compare"));

    /* a base name that differs is reported, never refuses */
    as_built(seen);
    seen[3].super = "IOService";
    T("a base whose name differs: ok, and said", nvga_layout_decide(&r, rows, seen, N, &ioService, vts, nv, "25G342", "") ==
      kNvLayoutOk && r.tally.superDiff == 1 && strstr(r.text, ", 1 base name differs"));

    /* vtable lengths: reported, never refuse */
    as_built(seen);
    unsigned short_ok = 0, long_ok = 0;
    for (unsigned i = 1; i < NV; i++) {
        nv = make_vts(&ioService, vts, (int) i, -1);
        if (nvga_layout_decide(&r, rows, seen, N, &ioService, vts, nv, "25G342", "") == kNvLayoutOk &&
            r.vt.shorter == 1 && r.tally.vtables == 16 && strstr(r.vt.text, "differ: ") == r.vt.text &&
            strstr(r.vt.text, "shorter: reported only"))
            short_ok++;
        nv = make_vts(&ioService, vts, (int) i, +1);
        if (nvga_layout_decide(&r, rows, seen, N, &ioService, vts, nv, "25G342", "") == kNvLayoutOk &&
            r.vt.longer == 1 && r.tally.vtables == 16 && strstr(r.vt.text, "longer: reported only"))
            long_ok++;
    }
    T("each family vtable that reads shorter is reported and refuses nothing", short_ok == NV - 1);
    T("each family vtable that reads longer is reported and refuses nothing", long_ok == NV - 1);
    nv = make_vts(&ioService, vts, 0, -1);
    T("IOService not as expected: no table is compared, sizes still decide",
      nvga_layout_decide(&r, rows, seen, N, &ioService, vts, nv, "25G342", "") == kNvLayoutOk && !r.vt.calibrated &&
      r.tally.vtables == 0 && !strncmp(r.vt.text, "not compared: IOService 265/266", 31) &&
      strstr(r.text, "vtables not compared"));
    seen[0].size = 0x90;
    T("control: the same uncalibrated kernel with a size that differs still refuses",
      nvga_layout_decide(&r, rows, seen, N, &ioService, vts, nv, "25G342", "") == kNvLayoutRefused);
    as_built(seen);
    T("no vtables at all: sizes decide", nvga_layout_decide(&r, rows, seen, N, nullptr, nullptr, 0, "", "") == kNvLayoutOk &&
      !strcmp(r.vt.text, "not compared: no table"));

    /* the properties fit their buffers */
    nv = make_vts(&ioService, vts, -1, 0);
    nvga_layout_decide(&r, rows, seen, N, &ioService, vts, nv, "25G342", "25.7.0");
    T("the vtable line for all 18 tables is not cut", strlen(r.vt.text) + 1 < sizeof r.vt.text);
    as_built(seen);
    seen[N - 1] = { false, 0, nullptr };
    seen[0].size = 0x12345;
    nvga_layout_decide(&r, rows, seen, N, &ioService, vts, nv, "25G342aaaaaaaaaaaaaaaaaaaaaaaaa", "25.7.0");
    T("the longest refusal text is terminated inside its buffer", strlen(r.text) < sizeof r.text && nvLayoutTextRefused(r.text));

    /* the slots: a kernel whose vtables hold, slot for slot, the table's symbols */
    static const nvga_layout_slot slot_rows[] = {
#define SLOT(vt, slot, n) { vt, slot, n },
        NVGA_IOFAM_SLOT_ROWS(SLOT)
    };
#define SYMNAME(n, sym) sym,
    static const char *const names[] = { NVGA_IOFAM_SLOT_SYMS(SYMNAME) };
    const unsigned n_slot = sizeof slot_rows / sizeof slot_rows[0], n_sym = sizeof names / sizeof names[0];
    static const void *expect[4096];
    for (unsigned i = 0; i < n_sym; i++) expect[i] = &expect[i];   // any distinct address per symbol
    NvLayoutVt all[64];
    auto build = [&]() {
        as_built(seen);
        nv = make_vts(&ioService, vts, -1, 0);
        for (unsigned k = 0; k < n_slot; k++)
            tables[slot_rows[k].vt].w[2 + slot_rows[k].slot] = expect[slot_rows[k].sym];
        all[0] = ioService;
        for (unsigned i = 0; i < nv; i++) all[i + 1] = vts[i];
    };
    const nvga_layout_check chk = { slot_rows, n_slot, all, NV, expect, names };
    auto decide = [&](const char *b) {
        return nvga_layout_decide(&r, rows, seen, N, &ioService, vts, nv, b, "", &chk);
    };
    unsigned first_of = 0;   // a row of a family table, for the moves below
    while (slot_rows[first_of].vt == 0) first_of++;

    build();
    T("the table's slots: ok and verified", decide("25G342") == kNvLayoutOk && r.verified &&
      r.slots.compared == n_slot && !r.slots.bad);
    build();
    {   // two methods swapped: every class size and vtable length stays as the table says
        const nvga_layout_slot a = slot_rows[first_of + 4], c = slot_rows[first_of + 5];
        tables[a.vt].w[2 + a.slot] = expect[c.sym];
        tables[c.vt].w[2 + c.slot] = expect[a.sym];
    }
    T("same sizes, two methods moved: refused", decide("25G999") == kNvLayoutRefused && !r.verified &&
      r.slots.bad == 2 && nvLayoutTextRefused(r.text) && strstr(r.text, "IOGraphicsAccelerator2 slot"));
    unsigned one_each = 0;
    for (unsigned v = 1; v < NV; v++) {
        build();
        for (unsigned k = 0; k < n_slot; k++)
            if (slot_rows[k].vt == v) { tables[v].w[2 + slot_rows[k].slot] = fn; break; }
        if (decide("25G342") == kNvLayoutRefused && r.slots.bad == 1 && strstr(r.text, vt_names[v])) one_each++;
    }
    T("one other function in any family table refuses and names it", one_each == NV - 1);
    build();
    make_vt(&tables[0], vt_slots[0], false);   // IOService's words are not the table's symbols: the reading is not believed
    T("IOService does not calibrate: slots not compared, not verified", decide("25G342") == kNvLayoutOk &&
      !r.verified && r.slots.compared == 0);
    build();
    tables[2].w[2 + vt_slots[2]] = fn;
    T("calibrated, and a table that reads longer: refused", decide("25G999") == kNvLayoutRefused && !r.verified &&
      strstr(r.text, "another length"));
    build();
    seen[20].size += 0x10;
    T("calibrated, and a size that differs: the size is what is said", decide("25G999") == kNvLayoutRefused &&
      !r.verified && strstr(r.text, rows[20].name));

    /* the witnesses of the raw offsets: bytes of Apple's functions */
    {
        static const unsigned char f0[] = { 0x55, 0x48, 0x8b, 0x97, 0xe0, 0x00, 0x00, 0x00, 0xc3 };
        static const unsigned char f1[] = { 0x55, 0x80, 0x7f, 0x14, 0xc0, 0xc3 };
        static const unsigned char moved[] = { 0x55, 0x48, 0x8b, 0x97, 0xe8, 0x00, 0x00, 0x00, 0xc3 };
        static const nvga_witness w[] = { { 0, 9, "\x48\x8b\x97\xe0\x00\x00\x00", 7, "resource +0xe0" },
                                          { 1, 6, "\x80\x7f\x14\xc0", 4, "resource +0x14" } };
        const unsigned char *ok[] = { f0, f1 }, *bad[] = { moved, f1 }, *none[] = { f0, nullptr };
        T("witnesses: every needed instruction is there", !nvga_witness_missing(w, 2, ok));
        const char *m = nvga_witness_missing(w, 2, bad);
        T("a field moved, same class size: named", m && !strcmp(m, "resource +0xe0"));
        m = nvga_witness_missing(w, 2, none);
        T("a function that is not there: named", m && !strcmp(m, "resource +0x14"));
        static const nvga_witness cut[] = { { 0, 7, "\x48\x8b\x97\xe0\x00\x00\x00", 7, "outside the window" } };
        T("nothing past the window counts", nvga_witness_missing(cut, 1, ok) != nullptr);
    }

    printf(fails ? "\n%d FAILED\n" : "\nall passed\n", fails);
    return fails != 0;
}
