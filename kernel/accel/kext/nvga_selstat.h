// SPDX-License-Identifier: GPL-3.0-only
// NVGA A4: who calls which selector of the family's user clients, how often, and with which error. Published by
// nvga_gate.cpp as the ioreg property "nvga-selectors" next to "nvga-slots", so that a K1 boot reads with plain `ioreg`
// (no root, no kernel log, no dtrace) what WindowServer and Metal ask of the accelerator, and what the family refuses.
//
// One record per (user client kind, selector, process name). Each holds the number of calls, and for up to
// NVGA_SELSTAT_RCS distinct non-zero return codes how many times each came back; further distinct codes are summed in
// rc_other. A user client open (IOGraphicsAccelerator2::newUserClient) is recorded as kind NVGA_UC_OPEN with the
// client type as its selector, so the clients NVGA cannot subclass (display pipe, SurfaceMTL, GL drawable, memory
// info) are still seen, with the error of a refused open.
//
// Lock-free, so it can be called from any user client thread without a lock of NVGA's own around the family's: a
// record is claimed by a compare-and-swap of its key in an open-addressed table, filled, then marked ready; counters
// are relaxed atomic adds. Records are never removed. When the table is full a call is only counted in `dropped`. The
// process name is told apart by a 32-bit FNV-1a hash in the key (two names with the same hash would share a record;
// the published name is the first one seen).
//
// Plain C and C++ (no IOKit): the cloud's host test (host/test_nvga_selstat.c) runs it under ASan/UBSan and threads.
#pragma once
#include <stdint.h>

#define NVGA_SELSTAT_SLOTS 256u          // power of two
#define NVGA_SELSTAT_RCS 4
#define NVGA_SELSTAT_NAME 20             // MAXCOMLEN (16) + NUL, padded

enum nvga_uc_kind {
    NVGA_UC_OPEN = 1,                    // newUserClient: selector = client type, rc = the open's result
    NVGA_UC_DEVICE = 2,                  // IOAccelDevice2 (NVGADevice)
    NVGA_UC_SHARED = 3,                  // IOAccelSharedUserClient2 (NVGASharedUserClient)
    NVGA_UC_QUEUE = 4,                   // IOAccelCommandQueue (NVGACommandQueue)
    NVGA_UC_SURFACE = 5,                 // IOAccelLegacySurface (NVGASurface)
    NVGA_UC_2D = 6,                      // IOAccel2DContext2 (NVGA2DContext)
    NVGA_UC_NVGA = 7,                    // NVGA's own user client (NVGA_UC_CONTROL, A4); its opens are selector
                                         // NVGA_SELSTAT_OPEN | (type & 0xffff), its calls the NVGA_SEL_* selector
};
#define NVGA_SELSTAT_OPEN 0x800000u      // kind NVGA_UC_NVGA: an open of type 0x4e47xxxx, not a selector

struct nvga_selstat_rec {
    uint64_t key;                        // 0: free; else nvga_selstat_key()
    uint32_t ready;                      // 1 once name is written
    char name[NVGA_SELSTAT_NAME];
    uint64_t calls;
    uint32_t rc_code[NVGA_SELSTAT_RCS];  // 0: free
    uint64_t rc_n[NVGA_SELSTAT_RCS];
    uint64_t rc_other;
};

struct nvga_selstat {
    struct nvga_selstat_rec rec[NVGA_SELSTAT_SLOTS];
    uint64_t total;                      // every call, recorded or dropped
    uint64_t dropped;                    // calls with no free record
};

static inline uint32_t nvga_selstat_fnv(const char *s)
{
    uint32_t h = 2166136261u;
    for (unsigned i = 0; i < NVGA_SELSTAT_NAME && s[i]; i++)
        h = (h ^ (uint8_t) s[i]) * 16777619u;
    return h;
}

// kind (8 bits) | selector (24 bits, larger ones saturate to 0xffffff) | name hash (32 bits); never 0 (kind >= 1)
static inline uint64_t nvga_selstat_key(unsigned kind, uint32_t selector, const char *name)
{
    uint64_t sel = selector > 0xffffffu ? 0xffffffu : selector;
    return ((uint64_t) (kind & 0xffu) << 56) | (sel << 32) | nvga_selstat_fnv(name);
}

static inline unsigned nvga_selstat_kind(uint64_t key) { return (unsigned) (key >> 56); }
static inline uint32_t nvga_selstat_selector(uint64_t key) { return (uint32_t) (key >> 32) & 0xffffffu; }

static inline void nvga_selstat_rc(struct nvga_selstat_rec *r, uint32_t rc)
{
    for (unsigned i = 0; i < NVGA_SELSTAT_RCS; i++) {
        uint32_t c = __atomic_load_n(&r->rc_code[i], __ATOMIC_ACQUIRE);
        if (c == 0) {
            uint32_t zero = 0;
            if (__atomic_compare_exchange_n(&r->rc_code[i], &zero, rc, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
                c = rc;
            else
                c = zero;                // another thread claimed it meanwhile: its code is in `zero`
        }
        if (c == rc) {
            __atomic_fetch_add(&r->rc_n[i], 1, __ATOMIC_RELAXED);
            return;
        }
    }
    __atomic_fetch_add(&r->rc_other, 1, __ATOMIC_RELAXED);
}

// Count one call. name: the calling process (proc_selfname), NUL-terminated within NVGA_SELSTAT_NAME. rc: the call's
// IOReturn (0 is success and is only counted in calls).
static inline void nvga_selstat_hit(struct nvga_selstat *t, unsigned kind, uint32_t selector, const char *name,
                                    uint32_t rc)
{
    __atomic_fetch_add(&t->total, 1, __ATOMIC_RELAXED);
    uint64_t key = nvga_selstat_key(kind, selector, name);
    uint32_t h = (uint32_t) (key ^ (key >> 29) ^ (key >> 47)) * 2654435761u;
    for (unsigned probe = 0; probe < NVGA_SELSTAT_SLOTS; probe++) {
        struct nvga_selstat_rec *r = &t->rec[(h + probe) & (NVGA_SELSTAT_SLOTS - 1)];
        uint64_t k = __atomic_load_n(&r->key, __ATOMIC_ACQUIRE);
        if (k == 0) {
            uint64_t zero = 0;
            if (__atomic_compare_exchange_n(&r->key, &zero, key, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
                unsigned i = 0;
                for (; i + 1 < NVGA_SELSTAT_NAME && name[i]; i++)
                    r->name[i] = name[i];
                r->name[i] = 0;
                __atomic_store_n(&r->ready, 1, __ATOMIC_RELEASE);
                k = key;
            } else {
                k = zero;
            }
        }
        if (k != key)
            continue;
        __atomic_fetch_add(&r->calls, 1, __ATOMIC_RELAXED);
        if (rc)
            nvga_selstat_rc(r, rc);
        return;
    }
    __atomic_fetch_add(&t->dropped, 1, __ATOMIC_RELAXED);
}

static inline const char *nvga_selstat_kind_name(unsigned kind)
{
    switch (kind) {
    case NVGA_UC_OPEN: return "open";
    case NVGA_UC_DEVICE: return "Device2";
    case NVGA_UC_SHARED: return "Shared2";
    case NVGA_UC_QUEUE: return "CommandQueue";
    case NVGA_UC_SURFACE: return "Surface";
    case NVGA_UC_2D: return "2DContext";
    case NVGA_UC_NVGA: return "NVGA";
    default: return "?";
    }
}
