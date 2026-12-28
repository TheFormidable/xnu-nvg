// SPDX-License-Identifier: GPL-3.0-only
// NVGAccelerator, A6: the layout guard's kernel side (rules in nvga_layout.h, 2508c38b:docs/historico/diseno/NVGA-A6-publicacion.md §2). Mac SDK
// only, like nvga_gate.cpp. Structure taken from the reference driver's NVAccel (kexts/NVRM/nvrm_layout.h and accel/nvaccel_layout.h,
// written in this project): the class registry gives each class's size and base, the vtables are read up to their first
// null word, the first caller evaluates and every later caller reads its result.
#include "NVGAccelerator.h"
#include "nvga_layout.h"
#include <IOKit/IOLib.h>
#include <libkern/OSAtomic.h>
#include <libkern/c++/OSMetaClass.h>
#include <libkern/c++/OSSymbol.h>
#include <libkern/version.h>
#include <sys/sysctl.h>

// The family's vtables (and IOService's, the calibration), by their exported symbols, which the generated table checked
// (gen_family_headers.py refuses one that is not exported). The words before slot 0 are the offset-to-top and the RTTI
// pointer, so a table's slots start at +2.
#define NVGA_VT_DECL(cls, sym, slots) extern "C" const void *const nvga_layout_vt_##cls[] __asm(sym);
NVGA_IOFAM_LAYOUT_VTABLES(NVGA_VT_DECL)
// The functions the slot rows name. Only their addresses are used.
#define NVGA_SYM_DECL(n, sym) extern "C" void nvga_layout_sym_##n(void) __asm(sym);
NVGA_IOFAM_SLOT_SYMS(NVGA_SYM_DECL)

#ifdef NVGA_WITNESS_HEADER
#include NVGA_WITNESS_HEADER
#define NVGA_WSYM_DECL(n, sym) extern "C" void nvga_witness_fn_##n(void) __asm(sym);
NVGA_WITNESS_SYMS(NVGA_WSYM_DECL)
#endif

namespace {
struct nvga_layout_once {
    volatile UInt32 word;   // 0 not run, 1 running, 2 done
    nvga_layout_result r;
    const char *unproven;     // nvgak::layout_unproven
};
nvga_layout_once g_layout;   // static storage: zero, and one per boot (the kext stays loaded once started, A6)
}

static void nvga_layout_evaluate(nvga_layout_result *r)
{
#define NVGA_ROW(c, b, s, n) { #c, #b, s, n },
    static const nvga_layout_row rows[] = { NVGA_IOFAM_LAYOUT_ROWS(NVGA_ROW) };
#undef NVGA_ROW
    const unsigned n_rows = sizeof rows / sizeof rows[0];
    // Static, not on the stack (27 rows and 18 vtables were 1 KiB of probe's frame): only the caller that won
    // g_layout.word runs this, once per boot.
    static NvLayoutSeen seen[sizeof rows / sizeof rows[0]];
    for (unsigned i = 0; i < n_rows; i++) {
        seen[i].present = false;
        seen[i].size = 0;
        seen[i].super = nullptr;
        const OSSymbol *sym = OSSymbol::withCStringNoCopy(rows[i].name);
        const OSMetaClass *meta = sym ? OSMetaClass::getMetaClassWithName(sym) : nullptr;
        if (sym)
            sym->release();
        if (meta) {
            const OSMetaClass *base = meta->getSuperClass();
            seen[i].present = true;
            seen[i].size = meta->getClassSize();
            seen[i].super = base ? base->getClassName() : nullptr;
        }
    }
    // The table's symbols are stored without the +2 and the 2 words are skipped here, in code: a pointer in data to
    // another kernel collection's symbol loses its addend when the auxiliary collection is built, so a stored
    // "vtable + 16" reads the table's offset-to-top (0) and every family vtable looks empty.
#define NVGA_VT(c, sym, n) { #c, nvga_layout_vt_##c, n },
    static const NvLayoutVt raw[] = { NVGA_IOFAM_LAYOUT_VTABLES(NVGA_VT) };
#undef NVGA_VT
    const unsigned n_vt = sizeof raw / sizeof raw[0];
    static NvLayoutVt all[sizeof raw / sizeof raw[0]];
    for (unsigned i = 0; i < n_vt; i++) {
        const void *const *volatile p = raw[i].slots;   // volatile: the compiler may not fold the +2 back into data
        all[i] = { raw[i].name, p + 2, raw[i].built };
    }
#define NVGA_SYM_ADDR(n, sym) reinterpret_cast<const void *>(&nvga_layout_sym_##n),
    static const void *const expect[] = { NVGA_IOFAM_SLOT_SYMS(NVGA_SYM_ADDR) };
#undef NVGA_SYM_ADDR
#define NVGA_SYM_NAME(n, sym) sym,
    static const char *const names[] = { NVGA_IOFAM_SLOT_SYMS(NVGA_SYM_NAME) };
#undef NVGA_SYM_NAME
#define NVGA_SLOT_ROW(vt, slot, n) { vt, slot, n },
    static const nvga_layout_slot slot_rows[] = { NVGA_IOFAM_SLOT_ROWS(NVGA_SLOT_ROW) };
#undef NVGA_SLOT_ROW
    const nvga_layout_check check = { slot_rows, sizeof slot_rows / sizeof slot_rows[0], all, n_vt, expect, names };
    static char build[32];
    size_t len = sizeof build - 1;
    build[0] = 0;
    if (sysctlbyname("kern.osversion", build, &len, nullptr, 0) != 0)
        build[0] = 0;
    build[sizeof build - 1] = 0;
    nvga_layout_decide(r, rows, seen, n_rows, &all[0], &all[1], n_vt - 1, build, osrelease, &check);
}

// The raw offsets: nullptr when the running code of the family and of IOSurface still shows each of them.
static const char *nvga_witness_evaluate()
{
#ifdef NVGA_WITNESS_HEADER
#define NVGA_WSIZE(c, size) { c, size },
    static const struct { const char *name; unsigned size; } sizes[] = { NVGA_WITNESS_SIZES(NVGA_WSIZE) };
#undef NVGA_WSIZE
    for (const auto &z : sizes) {
        const OSSymbol *sym = OSSymbol::withCStringNoCopy(z.name);
        const OSMetaClass *meta = sym ? OSMetaClass::getMetaClassWithName(sym) : nullptr;
        if (sym)
            sym->release();
        if (!meta || meta->getClassSize() != z.size)
            return z.name;
    }
#define NVGA_WSYM_ADDR(n, sym) reinterpret_cast<const unsigned char *>(&nvga_witness_fn_##n),
    static const unsigned char *const fns[] = { NVGA_WITNESS_SYMS(NVGA_WSYM_ADDR) };
#undef NVGA_WSYM_ADDR
#define NVGA_WROW(fn, window, need, len, what) { fn, window, need, len, what },
    static const nvga_witness rows[] = { NVGA_WITNESS_ROWS(NVGA_WROW) };
#undef NVGA_WROW
    return nvga_witness_missing(rows, sizeof rows / sizeof rows[0], fns);
#else
    return "this table has no witnesses for its raw offsets";
#endif
}

const char *nvgak::layout_unproven()
{
    if (__atomic_load_n(&g_layout.word, __ATOMIC_ACQUIRE) != 2)
        return "not run";
    if (!g_layout.r.verified)
        return "the family's vtables could not all be compared";
    return g_layout.unproven;
}

const char *nvgak::layout_text()
{
    return __atomic_load_n(&g_layout.word, __ATOMIC_ACQUIRE) == 2 ? g_layout.r.text : "not run";
}

bool nvgak::layout_allows(IOService *provider)
{
    if (OSCompareAndSwap(0, 1, &g_layout.word)) {
        nvga_layout_evaluate(&g_layout.r);
        g_layout.unproven = g_layout.r.state == kNvLayoutOk ? nvga_witness_evaluate() : "the layout differs";
        IOLog("NVGA: layout de la familia: %s\n", g_layout.r.text);
        IOLog("NVGA: desplazamientos en el código de Apple: %s\n", g_layout.unproven ? g_layout.unproven : "todos");
        IOLog("NVGA: vtables de la familia: %s\n", g_layout.r.vt.text);
        IOLog("NVGA: ranuras de la familia: %u comparadas, %u distintas\n", g_layout.r.slots.compared,
              g_layout.r.slots.bad);
        OSCompareAndSwap(1, 2, &g_layout.word);
    } else {
        for (unsigned ms = 0; g_layout.word != 2 && ms < 5000; ms++)
            IOSleep(1);
        if (g_layout.word != 2) {   // the first caller is stuck: never attach on a verdict nobody finished
            IOLog("NVGA: layout sin veredicto tras 5 s; no se adjunta\n");
            return false;
        }
    }
    // On the PCI device, because a refused NVGA leaves no instance to read: the vtable line first, so that whoever finds
    // the verdict finds it too. Written on every probe of this boot (the same text each time).
    if (provider) {
        provider->setProperty("nvga-layout-vtables", g_layout.r.vt.text);
        provider->setProperty("nvga-layout-offsets", g_layout.unproven ? g_layout.unproven : "all shown");
        provider->setProperty("nvga-layout", g_layout.r.text);
    }
    if (g_layout.r.state != kNvLayoutOk)
        IOLog("NVGA: no se adjunta: la familia del acelerador no tiene el layout de la tabla (%s)\n", NVGA_IOFAM_BUILD);
    return g_layout.r.state == kNvLayoutOk;
}
