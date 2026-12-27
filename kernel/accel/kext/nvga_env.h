// SPDX-License-Identifier: GPL-3.0-only
// NVGAccelerator build environment: the macOS SDK on the Mac, or the cloud's host stubs (-DNVGA_HOST_STUBS=1), where
// the kext's translation units are compiled only to check their vtables (tools/check_vtable_obj.py), never run.
#pragma once
// The family layer's build: build_kext.sh passes NVGA_IOFAM_HEADER/NVGA_IOFAM_FIELDS_HEADER for the target macOS build
// (kern.osversion must equal NVGA_IOFAM_BUILD at probe); 25G342 when nothing is passed (CI, host checks).
#ifndef NVGA_IOFAM_HEADER
#define NVGA_IOFAM_HEADER "gen/iofam2_25G342.h"
#define NVGA_IOFAM_FIELDS_HEADER "gen/iofam2_25G342_fields.h"
#endif
#include NVGA_IOFAM_HEADER

#if NVGA_HOST_STUBS
extern "C" void IOLog(const char *, ...) __attribute__((format(printf, 1, 2)));
#define OSDefineMetaClassAndStructors(c, s) \
    c::c(const OSMetaClass *m) : s(m) {} \
    c::~c() {} \
    const OSMetaClass *c::getMetaClass() const { return nullptr; }
#define OSTypeAlloc(c) ((c *) nullptr)
#else
#include <IOKit/IOLib.h>
#endif
#include <stdint.h>

// Every family slot that NVGA reaches is counted, implemented or not, and the counts are published as the ioreg
// property "nvga-slots" (nvga_gate.cpp, every 2 s while they change): a K1 boot reads them with `ioreg -r -c
// NVGAccelerator -l`, without root or the kernel log (the 5th K1 boot showed no "NVGA:" lines). A slot is registered on
// its first call (lock-free push) and never unregistered: the records are static.
struct nvga_slot_stat {
    const char *name;
    int refused;                       // 1: A3m refuses this slot (it logs once, the first time)
    volatile uint64_t hits;
    struct nvga_slot_stat *next;
    volatile int linked;
};
namespace nvgak { extern struct nvga_slot_stat *volatile slot_list; }   // a C++ name (D-K23)
static inline void nvga_slot_hit(struct nvga_slot_stat *s)
{
    if (__atomic_fetch_add(&s->hits, 1, __ATOMIC_RELAXED) == 0 && s->refused)
        IOLog("NVGA: %s: sin implementar en A3m; se rechaza\n", s->name);
    if (__atomic_load_n(&s->linked, __ATOMIC_ACQUIRE))
        return;
    int no = 0;
    if (!__atomic_compare_exchange_n(&s->linked, &no, 1, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
        return;
    struct nvga_slot_stat *head = __atomic_load_n(&nvgak::slot_list, __ATOMIC_ACQUIRE);
    do {
        s->next = head;
    } while (!__atomic_compare_exchange_n(&nvgak::slot_list, &head, s, true, __ATOMIC_RELEASE, __ATOMIC_ACQUIRE));
}
#define NVGA_SLOT_(what, ref) do { \
        static struct nvga_slot_stat _nvga_st = { what, ref, 0, nullptr, 0 }; \
        nvga_slot_hit(&_nvga_st); \
    } while (0)
// a slot A3m implements: counted only
#define NVGA_SLOT(what) NVGA_SLOT_(what, 0)
// a slot A3m refuses (0 / NULL / false): counted, and logged the first time
#define NVGA_NOT_YET(what) NVGA_SLOT_(what, 1)
