/*
 * nvxnu_pcie.h: PCIe facts NVGRM reads from the card and what to do about them, as pure logic (no kernel call), so
 * host/test_pcie.c runs the same code as the kext.
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Written from the PCI Express Base Specification (Link Capabilities / Control / Status, Device Capabilities, ASPM
 * L1 exit latency, 7.5.3) and PCI 6.2.5.1 (BAR sizing). Reference for the behaviour: the reference driver's NVRM (nvrm_aspm.h,
 * nvrm_bar_recover.h); no code taken from it.
 *
 *  - link: what speed and width the card negotiated against what it supports (a x16 card in a x4 or Gen1 slot
 *    is the first thing to know when BAR1 or the copy engine looks slow);
 *  - ASPM: whether turning on L1 on both ends is allowed by the capabilities and the latency the card accepts;
 *  - BAR: the size a BAR reports after all ones were written to it, and the firmware-assigned range from the
 *    "assigned-addresses" property (a list of 5-cell entries) when the BAR was moved out of reach of the probe.
 * Nothing here writes to config space: the plan only says which bits to set, and nvgaspm=1 is what lets the kext do it.
 */
#ifndef NVXNU_PCIE_H
#define NVXNU_PCIE_H
#include <stdint.h>
#ifdef KERNEL
#include <sys/systm.h>
#else
#include <stdio.h>
#endif

/* ---- the link ---------------------------------------------------------------------------------------------- */

/* Link speed code (Link Capabilities 3:0 / Link Status 3:0) -> GT/s times ten; 0 for an unknown code. */
static inline unsigned nvxnu_pcie_gts10(unsigned code)
{
    static const unsigned short t[] = { 0, 25, 50, 80, 160, 320, 640 };
    return code < sizeof t / sizeof t[0] ? t[code] : 0;
}

struct nvxnu_pcie_link {
    unsigned max_speed, max_width;   /* what the card supports (Link Capabilities) */
    unsigned cur_speed, cur_width;   /* what it negotiated (Link Status) */
};

static inline void nvxnu_pcie_link_decode(uint32_t lnkcap, uint32_t lnksta, struct nvxnu_pcie_link *l)
{
    l->max_speed = lnkcap & 0xf;
    l->max_width = (lnkcap >> 4) & 0x3f;
    l->cur_speed = lnksta & 0xf;
    l->cur_width = (lnksta >> 4) & 0x3f;
}

/* 1 when the link runs below what the card supports in speed or in width. A card that is idle may train down on
 * purpose (power saving), so this is a hint, never an error. */
static inline int nvxnu_pcie_link_narrow(const struct nvxnu_pcie_link *l)
{
    return l->cur_width < l->max_width || l->cur_speed < l->max_speed;
}

static inline void nvxnu_pcie_link_text(char *out, unsigned n, const struct nvxnu_pcie_link *l)
{
    const unsigned cs = nvxnu_pcie_gts10(l->cur_speed), ms = nvxnu_pcie_gts10(l->max_speed);
    snprintf(out, n, "x%u %u.%u GT/s (card supports x%u %u.%u GT/s)%s", l->cur_width, cs / 10, cs % 10, l->max_width,
             ms / 10, ms % 10, nvxnu_pcie_link_narrow(l) ? " - below capability" : "");
}

/* ---- ASPM -------------------------------------------------------------------------------------------------- */

/* One end of the link: the three registers of its PCIe capability the decision needs. devcap = Device Capabilities
 * (cap+0x04), lnkcap = Link Capabilities (cap+0x0c), lnkctl = Link Control (cap+0x10). */
struct nvxnu_aspm_end { int present; uint32_t devcap, lnkcap, lnkctl; };

enum nvxnu_aspm_why { NVXNU_ASPM_ENABLE = 0, NVXNU_ASPM_NO_CAP, NVXNU_ASPM_ENDPOINT_NO_L1, NVXNU_ASPM_UPSTREAM_NO_L1,
                      NVXNU_ASPM_LATENCY, NVXNU_ASPM_ALREADY };

/* Worst L1 exit latency in nanoseconds for the code in Link Capabilities 17:15 (0 = under 1 us ... 7 = over 64 us).
 * The upper bound of each band is used; code 7 has none, so it reports a value above the largest acceptable one. */
static inline unsigned nvxnu_aspm_l1_exit_ns(unsigned code)
{
    static const unsigned t[] = { 1000, 2000, 4000, 8000, 16000, 32000, 64000, 1000000 };
    return t[code & 7];
}
/* The L1 latency the endpoint accepts (Device Capabilities 11:9, 7 = no limit) in nanoseconds; 0xffffffff = no limit. */
static inline unsigned nvxnu_aspm_l1_accept_ns(unsigned code)
{
    return (code & 7) == 7 ? 0xffffffffu : nvxnu_aspm_l1_exit_ns(code);
}

/* May L1 be turned on at both ends? On ENABLE the new Link Control values are in *ep_ctl and *up_ctl (their other bits
 * are kept; L0s is never turned on here, it costs wake-up time the GPU does not give back). */
static inline enum nvxnu_aspm_why nvxnu_aspm_plan(const struct nvxnu_aspm_end *ep, const struct nvxnu_aspm_end *up,
                                                  uint32_t *ep_ctl, uint32_t *up_ctl)
{
    if (!ep || !up || !ep->present || !up->present) return NVXNU_ASPM_NO_CAP;
    if (!(((ep->lnkcap >> 10) & 3) & 2)) return NVXNU_ASPM_ENDPOINT_NO_L1;
    if (!(((up->lnkcap >> 10) & 3) & 2)) return NVXNU_ASPM_UPSTREAM_NO_L1;
    {
        const unsigned a = (ep->lnkcap >> 15) & 7, b = (up->lnkcap >> 15) & 7;
        const unsigned worst = nvxnu_aspm_l1_exit_ns(a > b ? a : b);
        if (worst > nvxnu_aspm_l1_accept_ns((ep->devcap >> 9) & 7)) return NVXNU_ASPM_LATENCY;
    }
    if ((ep->lnkctl & 2u) && (up->lnkctl & 2u)) return NVXNU_ASPM_ALREADY;
    *ep_ctl = ep->lnkctl | 2u;
    *up_ctl = up->lnkctl | 2u;
    return NVXNU_ASPM_ENABLE;
}

static inline const char *nvxnu_aspm_why_text(enum nvxnu_aspm_why w)
{
    switch (w) {
    case NVXNU_ASPM_ENABLE: return "L1 may be enabled";
    case NVXNU_ASPM_NO_CAP: return "no PCIe capability on the card or its upstream port";
    case NVXNU_ASPM_ENDPOINT_NO_L1: return "the card does not support L1";
    case NVXNU_ASPM_UPSTREAM_NO_L1: return "the upstream port does not support L1";
    case NVXNU_ASPM_LATENCY: return "L1 exit latency is more than the card accepts";
    case NVXNU_ASPM_ALREADY: return "L1 was already on (firmware)";
    }
    return "?";
}

/* ---- BARs -------------------------------------------------------------------------------------------------- */

/* The size a BAR reports after all ones were written to it. lo and hi are the read-back values (hi only for a 64-bit
 * BAR). An I/O BAR, one that reads back no size bits, and one that reads all ones have size 0. */
static inline uint64_t nvxnu_bar_size_from_probe(uint32_t lo, uint32_t hi, int is64)
{
    uint64_t mask;
    if ((lo & 1u) || lo == 0xffffffffu) return 0;     /* I/O BAR, or a dead device that reads all ones */
    mask = lo & ~0xfull;
    if (is64) mask |= (uint64_t)hi << 32;
    if (!mask) return 0;                              /* no size bits stuck: the BAR is not implemented */
    if (!is64) mask |= 0xffffffff00000000ull;
    return ~mask + 1;
}

/* The firmware-assigned range of the BAR whose config register is reg_off, out of the "assigned-addresses" cells
 * (phys.hi, phys.mid, phys.lo, size.hi, size.lo per entry; phys.hi low byte = register, bits 25:24 = space, 2 = 32-bit
 * memory, 3 = 64-bit memory). 1, with the address and size set, when a memory entry with a non-zero range exists. */
static inline int nvxnu_assigned_lookup(const uint32_t *cells, unsigned ncells, unsigned reg_off, uint64_t *addr,
                                        uint64_t *size)
{
    unsigned i;
    for (i = 0; cells && i + 5 <= ncells; i += 5) {
        const unsigned space = (cells[i] >> 24) & 3u;
        uint64_t a, s;
        if ((cells[i] & 0xffu) != reg_off || space < 2) continue;
        a = ((uint64_t)cells[i + 1] << 32) | cells[i + 2];
        s = ((uint64_t)cells[i + 3] << 32) | cells[i + 4];
        if (!a || !s) continue;
        *addr = a;
        *size = s;
        return 1;
    }
    return 0;
}

/* "none" without the Resizable BAR capability, "on" when the firmware sized BAR1 above the classic 256 MiB window,
 * "off" otherwise. */
static inline const char *nvxnu_rebar_state(int capability, uint64_t firmware_bytes)
{
    if (!capability) return "none";
    return firmware_bytes > (256ull << 20) ? "on" : "off";
}

#endif
