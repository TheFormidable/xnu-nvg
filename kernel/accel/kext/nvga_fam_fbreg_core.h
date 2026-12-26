/* SPDX-License-Identifier: GPL-3.0-only
 * Provenance: NVGA A8 (2508c38b:docs/historico/diseno/NVGA-A8-sala-limpia.md §11), written from the clean-room specification (spec 08 §1-§3,
 * 01 §3 step 7.13) and NVGA's own code only.
 *
 * Late registration of NVGFramebuffer's framebuffers in the family's display machine, and the arming that follows it:
 * the pure part.
 *
 * The family sweeps for framebuffers once, in IOAccelDisplayMachine::start(pci); on this machine NVGFramebuffer
 * publishes its IOFramebuffer after the accelerator started, so the sweep never sees it and the family never makes a
 * display pipe for it. The kext (nvga_fam_fbreg.cpp) therefore watches the first publication of NVGFramebuffer and
 * keeps each framebuffer in a table indexed by its head (spec 08 §1.1). Root's arming then registers the heads still
 * pending, in head order, with IOAccelDisplayMachine::found_framebuffer (spec 08 §1.2), and, when the family's count
 * of framebuffers grew, delivers a mode change so that the new pipes come alive (spec 08 §2).
 *
 * The family stores the pipe that found_framebuffer makes without checking it, and counts the framebuffer anyway: a
 * NULL pipe in its table makes the next broadcast dereference NULL. So every registration checks that the count grew
 * by exactly one, that the new pipe exists and that it drives this framebuffer, and gives the count back when the pipe
 * is NULL. When the count cannot be given back (the family's field is not known), the table is marked poisoned: no
 * further registration, and NVGA itself never delivers a mode change again.
 *
 * IOKit is behind struct nvga_fbreg_ops: the kext fills it with the display machine and the family's fields, the host
 * test (host/test_nvga_fam_fbreg.c) with a model of the family. Plain C, valid C++, no Apple header, no libc. The
 * caller serialises every call on one table (the kext's registration lock).
 */
#ifndef NVGA_FAM_FBREG_CORE_H
#define NVGA_FAM_FBREG_CORE_H
#include <stdint.h>
#include "nvga_fam_ioreturn.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The heads of one GPU that NVGA registers (NVGA_MAX_HEADS of nvga_core.h; the kext checks they agree). Head 4 of the
 * original is the hybrid iGPU path, out of scope (spec 08, preamble). Only head 0 can be the primary (spec 08 §1.1). */
#define NVGA_FBREG_HEADS 4u

/* What nvga_fbreg_publish did with a newly published framebuffer (spec 08 §1.1). */
#define NVGA_FBREG_PUB_STORED       0u   /* kept in its head's slot: the caller's retain now belongs to the table */
#define NVGA_FBREG_PUB_OUT_OF_RANGE 1u   /* index >= NVGA_FBREG_HEADS: not kept, it will have no pipe */
#define NVGA_FBREG_PUB_DUPLICATE    2u   /* the slot already holds another framebuffer: the first one keeps it */
#define NVGA_FBREG_PUB_AGAIN        3u   /* this very framebuffer is already in its slot (a second notification) */
#define NVGA_FBREG_PUB_NULL         4u   /* no framebuffer */

/* How a registration walk ended (spec 08 §1.2), for the log and ioreg. */
enum nvga_fbreg_status {
    NVGA_FBREG_DONE = 0,          /* reached an empty slot or the last head: everything before it is registered */
    NVGA_FBREG_NO_MACHINE,        /* no display machine: nothing registered */
    NVGA_FBREG_NO_PRIMARY,        /* head 0 not published: nothing registered */
    NVGA_FBREG_COUNT_UNKNOWN,     /* the family's count cannot be read: found_framebuffer not called */
    NVGA_FBREG_COUNT_STUCK,       /* found_framebuffer did not grow the count */
    NVGA_FBREG_COUNT_JUMP,        /* the count changed by something other than +1 */
    NVGA_FBREG_PIPE_UNKNOWN,      /* the family's pipe table cannot be read */
    NVGA_FBREG_PIPE_NULL,         /* NULL pipe: the count was given back */
    NVGA_FBREG_ROLLBACK_REFUSED,  /* NULL pipe and the count cannot be written: poisoned */
    NVGA_FBREG_PIPE_FB_UNKNOWN,   /* the pipe's framebuffer cannot be read: the pipe stays, not counted as piped */
    NVGA_FBREG_PIPE_OTHER_FB,     /* the pipe drives another framebuffer: the pipe stays, not counted as piped */
    NVGA_FBREG_POISONED,          /* an earlier NULL pipe could not be undone: nothing more is done */
    NVGA_FBREG_STATUS_COUNT
};
const char *nvga_fbreg_status_name(uint32_t status);

struct nvga_fbreg_slot {
    void *fb;              /* the framebuffer (retained by the kext), NULL while the head is not published */
    uint8_t registered;    /* found_framebuffer counted it in the family: never handed to found_framebuffer again */
};

struct nvga_fbreg_stats {
    uint64_t published, out_of_range, duplicates, again;   /* nvga_fbreg_publish */
    uint64_t walks, found_calls, registered, piped;        /* nvga_fbreg_register */
    uint64_t stuck, jumps, pipe_null, rollbacks, rollback_refused, other_fb, unknown;
    uint64_t levels, bad_levels, rescans, arms, redeliveries;
};

struct nvga_fbreg {
    struct nvga_fbreg_slot slot[NVGA_FBREG_HEADS];
    uint32_t published;    /* bit h: head h is in its slot ("publicada") */
    uint32_t piped;        /* bit h: head h has its own pipe in the family ("con pipe") */
    uint32_t poisoned;     /* a NULL pipe stayed in the family's table */
    uint32_t armed;        /* a mode change followed a registration that grew the count */
    uint32_t last_status, last_level;
    struct nvga_fbreg_stats st;
};

/* The family, as the kext reaches it. Every function gets ctx. A function that answers < 0 could not do it because the
 * fact it needs is not known (a family field without a known offset): the core then stops without guessing. */
struct nvga_fbreg_ops {
    void *ctx;
    int (*count)(void *ctx, uint32_t *n);               /* the display machine's framebuffer count */
    int (*set_count)(void *ctx, uint32_t n);            /* write that count (only to give back a NULL pipe's +1) */
    void (*found)(void *ctx, void *fb);                 /* IOAccelDisplayMachine::found_framebuffer(fb) */
    int (*pipe_at)(void *ctx, uint32_t i, void **pipe); /* the pipe at position i of the machine's table */
    int (*pipe_fb)(void *ctx, void *pipe, void **fb);   /* the framebuffer that pipe drives */
    void (*rescan)(void *ctx);                          /* the family's own sweep, IOAccelDisplayMachine::start(pci) */
    void (*mode_change)(void *ctx);                     /* display_mode_will_change(0), display_mode_did_change(0) */
};

/* Spec 08 §1.1, from the first-publish notification. index: the framebuffer's head (its IOFBDependentIndex, 0 when it
 * has none). Returns NVGA_FBREG_PUB_*; only with NVGA_FBREG_PUB_STORED does the table keep fb. */
uint32_t nvga_fbreg_publish(struct nvga_fbreg *r, void *fb, uint64_t index);

/* The primary framebuffer (head 0, spec 08 §1.1): what VRAM, scan-out and diagnostics use. NULL while unpublished. */
void *nvga_fbreg_primary(const struct nvga_fbreg *r);

/* Spec 08 §1.2: register the pending heads, slot 0 first. have_machine: the display machine exists. *before and
 * *after: the family's count around the walk (both 0 when it could not be read). Returns enum nvga_fbreg_status. */
uint32_t nvga_fbreg_register(struct nvga_fbreg *r, const struct nvga_fbreg_ops *ops, int have_machine,
                             uint32_t *before, uint32_t *after);

/* Spec 08 §2: whether a walk from `before` to `after` arms (the count grew, and no NULL pipe stayed behind). */
int nvga_fbreg_should_arm(const struct nvga_fbreg *r, uint32_t before, uint32_t after);

/* What nvga_fbreg_level did, besides its status. */
#define NVGA_FBREG_DID_REGISTER   1u   /* a registration walk ran */
#define NVGA_FBREG_DID_RESCAN     2u   /* the family's sweep ran again (level 2) */
#define NVGA_FBREG_DID_ARM        4u   /* the count grew: mode change delivered, armed */
#define NVGA_FBREG_DID_REDELIVER  8u   /* level 3, nothing new registered: the mode change delivered again */

struct nvga_fbreg_result {
    uint32_t ior;          /* NVGA_IOR_SUCCESS, or NVGA_IOR_BAD_ARGUMENT for a level outside 1..4 */
    uint32_t status;       /* enum nvga_fbreg_status of the walk (or of the sweep's count) */
    uint32_t did;          /* NVGA_FBREG_DID_* */
    uint32_t before, after;
};

/* Spec 08 §2, one arming level written by root:
 *   1  register the pending heads; arm if the count grew;
 *   2  if the count is 0, run the family's sweep again; arm if the count grew;
 *   3  (the caller opened the scan-out gate first) register the pending heads; if nothing new was registered, deliver
 *      the mode change again;
 *   4  as 3 (the caller also opened the aperture gate).
 * Without a display machine nothing is done. Arming delivers the mode change once and marks the table armed. */
struct nvga_fbreg_result nvga_fbreg_level(struct nvga_fbreg *r, const struct nvga_fbreg_ops *ops, uint32_t level,
                                          int have_machine);

#ifdef __cplusplus
}
#endif
#endif
