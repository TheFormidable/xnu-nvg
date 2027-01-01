/*
 * Guardia de disposición, parte del kernel (docs/reescritura/layout-kext.md; las reglas están en nvga_layout.h):
 * junta lo que el kernel en marcha dice de las clases y vtables de la familia y pide el veredicto, una vez por arranque.
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 TheFormidable
 */
#include "nvga_env.h"
#include <IOKit/IOLib.h>
#include <libkern/c++/OSMetaClass.h>
#include <libkern/c++/OSSymbol.h>
#include <sys/sysctl.h>
#ifdef NVGA_WITNESS_HEADER
#include NVGA_WITNESS_HEADER
#endif
#include "nvga_layout.h"

/* Las direcciones las pone el enlazador. Se guardan sin sumandos: la colección auxiliar los pierde
   (tools/check_data_addends.py). */
#define VT_DECL(c, sym, n) extern "C" const void *const nvga_vt_##c[] __asm__(sym);
NVGA_IOFAM_LAYOUT_VTABLES(VT_DECL)
#define SLOT_DECL(i, sym) extern "C" void nvga_slot_##i(void) __asm__(sym);
NVGA_IOFAM_SLOT_SYMS(SLOT_DECL)
#ifdef NVGA_WITNESS_HEADER
#define WIT_DECL(i, sym) extern "C" void nvga_wit_##i(void) __asm__(sym);
NVGA_WITNESS_SYMS(WIT_DECL)
#endif

namespace {

#define CLASS_ROW(c, b, s, n) { #c, #b, s, n },
const nvga_layout_row g_classes[] = { NVGA_IOFAM_LAYOUT_ROWS(CLASS_ROW) };

struct vt_source {
    const char *name;
    const void *const *symbol;
    int slots;
};
#define VT_ROW(c, sym, n) { #c, nvga_vt_##c, n },
const vt_source g_vt_sources[] = { NVGA_IOFAM_LAYOUT_VTABLES(VT_ROW) };   // IOService primero

#define SLOT_ROW(v, s, n) { v, s, n },
const nvga_layout_slot g_slots[] = { NVGA_IOFAM_SLOT_ROWS(SLOT_ROW) };
#define SLOT_NAME(i, sym) sym,
const char *const g_slot_names[] = { NVGA_IOFAM_SLOT_SYMS(SLOT_NAME) };
#define SLOT_ADDR(i, sym) reinterpret_cast<const void *>(&nvga_slot_##i),
const void *const g_slot_addrs[] = { NVGA_IOFAM_SLOT_SYMS(SLOT_ADDR) };

template <typename T, unsigned N> constexpr unsigned count(const T (&)[N]) { return N; }

enum { kIdle, kRunning, kDone };
int g_state = kIdle;
nvga_layout_result g_result;
const char *g_unproven;

const OSMetaClass *find_class(const char *name)
{
    const OSSymbol *key = OSSymbol::withCStringNoCopy(name);
    if (!key)
        return nullptr;
    const OSMetaClass *found = OSMetaClass::getMetaClassWithName(key);
    key->release();
    return found;
}

/* los offsets sueltos: los bytes del código de Apple que los enseñan, y los tamaños de clases ajenas a la capa */
const char *check_raw_offsets()
{
#ifndef NVGA_WITNESS_HEADER
    return "esta compilación no lleva testigos de los offsets sueltos";
#else
#define WIT_ADDR(i, sym) reinterpret_cast<const unsigned char *>(&nvga_wit_##i),
    static const unsigned char *const fns[] = { NVGA_WITNESS_SYMS(WIT_ADDR) };
#define WIT_ROW(f, window, bytes, len, what) { f, window, bytes, len, what },
    static const nvga_witness rows[] = { NVGA_WITNESS_ROWS(WIT_ROW) };
    if (const char *missing = nvga_witness_missing(rows, count(rows), fns)) {
        for (unsigned i = 0; i < count(rows); i++)   // every one that is missing: what adapting to this build needs
            if (nvga_witness_missing(&rows[i], 1, fns))
                IOLog("NVGA: testigo que falta %u: %s\n", i, rows[i].what);
        return missing;
    }
#define SIZE_ROW(name, size)                                  \
    {                                                         \
        const OSMetaClass *mc = find_class(name);             \
        if (!mc || mc->getClassSize() != (size))              \
            return "el tamaño de " name " no es el esperado"; \
    }
    NVGA_WITNESS_SIZES(SIZE_ROW)
    return nullptr;
#endif
}

void sysctl_text(const char *key, char *out, size_t size)
{
    size_t n = size;
    if (sysctlbyname(key, out, &n, nullptr, 0) != 0)
        out[0] = 0;
    out[size - 1] = 0;
}

void evaluate()
{
    char build[32] = {}, release[32] = {};
    sysctl_text("kern.osversion", build, sizeof build);
    sysctl_text("kern.osrelease", release, sizeof release);

    static NvLayoutSeen seen[count(g_classes)];
    for (unsigned i = 0; i < count(g_classes); i++) {
        const OSMetaClass *mc = find_class(g_classes[i].name);
        const OSMetaClass *base = mc ? mc->getSuperClass() : nullptr;
        seen[i] = { mc != nullptr, mc ? mc->getClassSize() : 0, base ? base->getClassName() : nullptr };
    }

    static NvLayoutVt vts[count(g_vt_sources)];
    for (unsigned i = 0; i < count(vts); i++)   // +2: desplazamiento y typeinfo delante de la primera ranura
        vts[i] = { g_vt_sources[i].name, g_vt_sources[i].symbol + 2, g_vt_sources[i].slots };

    const nvga_layout_check check = { g_slots, count(g_slots), vts, count(vts), g_slot_addrs, g_slot_names };
    nvga_layout_decide(&g_result, g_classes, seen, count(g_classes), &vts[0], vts + 1, count(vts) - 1, build, release,
                       &check);

    if (g_result.state != kNvLayoutOk)
        g_unproven = g_result.text;
    else if (!g_result.verified)
        g_unproven = "las vtables de la familia no se han podido comparar ranura a ranura";
    else
        g_unproven = check_raw_offsets();
    IOLog("NVGA: disposición: %s; vtables: %s\n", g_result.text, g_result.vt.text);
}

bool done() { return __atomic_load_n(&g_state, __ATOMIC_ACQUIRE) == kDone; }

}  // namespace

namespace nvgak {

bool layout_allows(IOService *provider)
{
    int expected = kIdle;
    if (__atomic_compare_exchange_n(&g_state, &expected, (int) kRunning, false, __ATOMIC_ACQUIRE, __ATOMIC_ACQUIRE)) {
        evaluate();
        __atomic_store_n(&g_state, (int) kDone, __ATOMIC_RELEASE);
    }
    while (!done())
        IOSleep(1);
    provider->setProperty("nvga-layout", g_result.text);
    provider->setProperty("nvga-layout-vtables", g_result.vt.text);
    return g_result.state == kNvLayoutOk;
}

const char *layout_unproven() { return done() ? g_unproven : "la guardia de disposición no se ha ejecutado"; }

const char *layout_text() { return done() ? g_result.text : "not run"; }

}  // namespace nvgak
