/*
 * nvxnu_pat.h: is a write-combined mapping really write-combined on this machine? Pure logic over the CPU's page
 * attribute table (IA32_PAT, MSR 0x277); no kernel call, so host/test_pat.c runs the same code as the kext.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Why it matters here: the RM and the framebuffer write VRAM through BAR1 with kIOMapWriteCombineCache. XNU maps that
 * with the PAT and PCD bits of the page-table entry, which selects PAT entry 6 (pmap_enter_options). Stock XNU
 * programs entry 6 as write-combining at boot and at wake. The "fix PAT" kernel patches common on AMD hackintoshes
 * replace the whole table: the default one leaves entry 6 uncached-minus, so every CPU store to BAR1 leaves the core
 * on its own (about 300 MB/s instead of several GB/s, 27 ms for one 4K frame); the other makes every entry
 * write-back, so the firmware's MTRRs decide. Nothing logged which table a machine ran, and a slow BAR1 looks like
 * a slow link from user space. NVGRM reads the table once at start, logs the verdict and publishes it on the
 * XnuNvgRM registry entry; it also puts entry 6 back to WC on every CPU (default since the K1 of 12-12; nvgpatwc=0 leaves the table alone) (the one change stock
 * XNU's pat_init makes). Reference for the behaviour: the reference driver's NVRM (nvrm_pat.h); the table values are the ones
 * the Intel SDM vol. 3 and the patch authors publish.
 */
#ifndef NVXNU_PAT_H
#define NVXNU_PAT_H
#include <stdint.h>
#ifdef KERNEL
#include <sys/systm.h>   /* snprintf */
#else
#include <stdio.h>
#endif

#define NVXNU_PAT_MSR 0x277u

/* Memory types a PAT entry can hold (SDM vol. 3, "Memory Types That Can Be Encoded With PAT"); 2 and 3 are reserved. */
enum { NVXNU_PAT_UC = 0, NVXNU_PAT_WC = 1, NVXNU_PAT_WT = 4, NVXNU_PAT_WP = 5, NVXNU_PAT_WB = 6, NVXNU_PAT_UCM = 7 };

/* The entry a write-combined mapping selects on XNU (PAT | PCD = 6) and the one an uncached mapping uses (PCD = 2). */
#define NVXNU_PAT_ENTRY_WC 6u
#define NVXNU_PAT_ENTRY_UC 2u

#define NVXNU_PAT_RESERVED_MASK 0xF8F8F8F8F8F8F8F8ull   /* the five high bits of every entry */

/* Tables worth naming. */
#define NVXNU_PAT_RESET     0x0007040600070406ull       /* the architectural reset value: entry 6 is UC- */
#define NVXNU_PAT_STOCK     0x0001040600070406ull       /* what stock XNU's pat_init leaves: entry 6 is WC */
#define NVXNU_PAT_FIX_A     0x0007010600070106ull       /* the default AMD "fix PAT": entry 6 is UC- */
#define NVXNU_PAT_FIX_B     0x0606060606060606ull       /* the other one: every entry write-back */

/* What the verdict says. */
enum { NVXNU_PAT_UNKNOWN = -1, NVXNU_PAT_NOT_WC = 0, NVXNU_PAT_IS_WC = 1, NVXNU_PAT_BY_MTRR = 2 };

struct nvxnu_pat_verdict {
    int wc;              /* NVXNU_PAT_* */
    unsigned pa6, pa2;   /* the types of the two entries, 0..7 (0 when unread) */
    const char *table;   /* the known table this is, or "unrecognised" */
    const char *words;   /* what it means for a write-combined mapping, in one sentence */
};

static inline unsigned nvxnu_pat_entry(uint64_t pat, unsigned i) { return (unsigned)(pat >> (8u * i)) & 7u; }

static inline const char *nvxnu_pat_type_name(unsigned t)
{
    switch (t) {
    case NVXNU_PAT_UC: return "UC";
    case NVXNU_PAT_WC: return "WC";
    case NVXNU_PAT_WT: return "WT";
    case NVXNU_PAT_WP: return "WP";
    case NVXNU_PAT_WB: return "WB";
    case NVXNU_PAT_UCM: return "UC-";
    default: return "reserved";
    }
}

/* A table that holds a reserved encoding or a reserved bit cannot have been written to the MSR by any code we know. */
static inline int nvxnu_pat_has_reserved(uint64_t pat)
{
    unsigned i;
    if (pat & NVXNU_PAT_RESERVED_MASK) return 1;
    for (i = 0; i < 8; i++) {
        const unsigned t = nvxnu_pat_entry(pat, i);
        if (t == 2u || t == 3u) return 1;
    }
    return 0;
}

static inline void nvxnu_pat_decode(uint64_t pat, int read_ok, struct nvxnu_pat_verdict *v)
{
    v->pa6 = 0; v->pa2 = 0;
    if (!read_ok) {
        v->wc = NVXNU_PAT_UNKNOWN; v->table = "not read";
        v->words = "the page attribute table could not be read on this CPU";
        return;
    }
    if (nvxnu_pat_has_reserved(pat)) {
        v->wc = NVXNU_PAT_UNKNOWN; v->table = "unrecognised";
        v->words = "reserved bits or encodings are set: not decoded";
        return;
    }
    v->pa6 = nvxnu_pat_entry(pat, NVXNU_PAT_ENTRY_WC);
    v->pa2 = nvxnu_pat_entry(pat, NVXNU_PAT_ENTRY_UC);
    v->table = pat == NVXNU_PAT_STOCK ? "macOS's own"
             : pat == NVXNU_PAT_FIX_A ? "AMD fix-PAT (default)"
             : pat == NVXNU_PAT_FIX_B ? "AMD fix-PAT (all write-back)"
             : pat == NVXNU_PAT_RESET ? "the power-on table, entry 6 never set"
             : "unrecognised";
    switch (v->pa6) {
    case NVXNU_PAT_WC:
        v->wc = NVXNU_PAT_IS_WC;
        v->words = "write-combined mappings are write-combined";
        break;
    case NVXNU_PAT_UC:
        v->wc = NVXNU_PAT_NOT_WC;
        v->words = "write-combined mappings are uncached: every CPU write through BAR1 goes out one store at a time";
        break;
    case NVXNU_PAT_UCM:
        /* UC- with an MTRR of WC still gives WC (SDM, "Effective Page-Level Memory Types"); the MTRRs are not read here */
        v->wc = NVXNU_PAT_NOT_WC;
        v->words = "write-combined mappings are uncached-minus: one store at a time through BAR1 unless an MTRR marks it WC";
        break;
    case NVXNU_PAT_WB:
        v->wc = NVXNU_PAT_BY_MTRR;
        v->words = "write-combined mappings are write-back in the table: the firmware's MTRRs decide their type";
        break;
    default: /* WT, WP */
        v->wc = NVXNU_PAT_NOT_WC;
        v->words = "write-combined mappings are write-through or write-protect: CPU writes through BAR1 are not combined";
        break;
    }
}

/* The table with entry 6 set to WC and the other seven untouched (the five reserved bits of entry 6 cleared). */
static inline uint64_t nvxnu_pat_with_wc6(uint64_t pat) { return (pat & ~(0xFFull << 48)) | (0x01ull << 48); }

/* Whether a table that was read should be changed: it holds no reserved encoding (not written by code we know, so left
 * alone) and entry 6 is not WC already. */
static inline int nvxnu_pat_fix_wanted(uint64_t pat, int read_ok)
{
    return read_ok && !nvxnu_pat_has_reserved(pat) && nvxnu_pat_entry(pat, NVXNU_PAT_ENTRY_WC) != NVXNU_PAT_WC;
}

/* The log line and registry text: "0x... (found 0x...; entry 6 UC-, entry 2 UC; table): words". */
static inline int nvxnu_pat_text(char *buf, unsigned long n, uint64_t found, uint64_t now, int read_ok,
                                 const struct nvxnu_pat_verdict *v)
{
    return snprintf(buf, n, "0x%016llx (found 0x%016llx; entry 6 %s, entry 2 %s; %s): %s", (unsigned long long)now,
                    (unsigned long long)found, read_ok ? nvxnu_pat_type_name(v->pa6) : "-",
                    read_ok ? nvxnu_pat_type_name(v->pa2) : "-", v->table, v->words);
}
#endif
