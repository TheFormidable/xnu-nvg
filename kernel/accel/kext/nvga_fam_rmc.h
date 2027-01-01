/* SPDX-License-Identifier: GPL-3.0-only
 * Provenance: NVGA A8 (2508c38b:docs/historico/diseno/NVGA-A8-sala-limpia.md), written from the clean-room specification (spec 02) and NVGA's
 * own code only.
 *
 * RM clients opened through the accelerator (spec 02 §2) and their carriers (spec 02 §3): the pure part.
 *
 * A sandboxed process (WindowServer, Metal's XPC compilers, App Store apps) may open user clients of an IOAccelerator
 * but not of an arbitrary service such as NVGRM's XnuNvgRM. So an RMT connection (nvga_abi.h: NVGA_UC_RMT_CTL is
 * Linux's /dev/nvidiactl, NVGA_UC_RMT_GPU its /dev/nvidiaN) is opened by IOServiceOpen on NVGAccelerator: the
 * accelerator asks NVGRM for an RMT user client made for the opening task, and attaches it under one of its carriers,
 * not under itself. A carrier is an empty IOService child of the accelerator; there are up to 32, used in turn,
 * because IOService::attach starts to sleep once a service has about 1019 children and Metal opens and closes many
 * RM clients.
 *
 * This file holds what can be decided without IOKit: which client types are RMT ones, the carrier table and its
 * round robin, the order of spec 02 §2 with the exact result of each failure and the unwinding of what was done, and
 * the life of the table (no open may still be using a carrier when the accelerator stops and lets the carriers go).
 * IOKit is behind struct nvga_rmc_ops: the kext (nvga_fam_rmc_kext.cpp) fills it with IOLock, IOService and NVGRM, the host
 * test (host/test_nvga_fam_rmc.c) with doubles. Plain C, valid C++, no Apple header, no libc.
 *
 * Ownership. The RM client is made for the task IOKit names as the opener (newUserClient's owningTask), with its
 * security token, and for nothing else: NVGRM ties the RMT connection to that task (nvg_rm_ptrs.h conn_owner), so
 * nvga_rm.c's checks that a client or a semaphore is the caller's hold for a connection carried here exactly as for
 * one opened on XnuNvgRM. Close: the client is NVGRM's own (XnuNvgRMT); its clientClose/clientDied close the
 * connection, run NVGRM's close hook (nvg_rm_ptrs.h set_close_hook) and terminate the client, which leaves its carrier.
 * Nothing of the client stays in this table: it only keeps the carriers.
 */
#ifndef NVGA_FAM_RMC_H
#define NVGA_FAM_RMC_H
#include <stdint.h>
#include "nvga_abi.h"
#include "nvga_fam_ioreturn.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NVGA_RMC_CARRIERS 32u

/* The RMT block of NVGA's user client types: NVGA_UC_RMT_CTL + RM kind, for RM kinds 0..255. NVGRM's XnuNvgRMT knows
 * kind 0 (control, NVGA_UC_RMT_CTL) and kind 1 (GPU, NVGA_UC_RMT_GPU), and its UVM kind 2 (NVGA_UC_RMT_UVM); any other kind
 * of the block still goes to the RM, which answers with its own refusal (spec 02, acceptance 4). Additive proposal for nvga_abi.h:
 * 2508c38b:docs/historico/diseno/NVGA-A8-sala-limpia.md §8. */
#define NVGA_RMC_RMT_FIRST NVGA_UC_RMT_CTL
#define NVGA_RMC_RMT_COUNT NVGA_UC_RMT_COUNT

/* Where newUserClient sends a type (spec 02 §1). */
#define NVGA_RMC_FAMILY 0u   /* not NVGA's prefix: IOGraphicsAccelerator2::newUserClient, untouched */
#define NVGA_RMC_NVGA   1u   /* NVGA's prefix, not the RMT block: NVGA's own user client (nvga_surf.cpp) */
#define NVGA_RMC_RMT    2u   /* the RMT block: nvga_rmc_open, *rm_kind = the RM kind */
uint32_t nvga_rmc_route(uint32_t type, uint32_t *rm_kind);

struct nvga_rmc_stats {
    uint64_t opens;           /* every nvga_rmc_open */
    uint64_t opened;          /* handed to IOKit */
    uint64_t refused_args;    /* not an RMT type, no task, no handler */
    uint64_t refused_closing; /* the accelerator was stopping */
    uint64_t no_rm;           /* step 1: no RM service */
    uint64_t rm_refused;      /* step 2: the RM's own error */
    uint64_t rm_empty;        /* step 2: success without a client */
    uint64_t no_carrier;      /* step 3 */
    uint64_t attach_failed;   /* step 4 */
    uint64_t start_failed;    /* step 5 */
    uint32_t last_rm_status;  /* the RM's last refusal */
};

struct nvga_rmc {
    void *carrier[NVGA_RMC_CARRIERS];   /* the kext's IOService carriers, each retained by the kext; [0, count) used */
    uint32_t count;
    uint32_t next;                      /* the round robin: moves on at every pick, carrier or not */
    uint32_t inflight;                  /* opens between enter and leave */
    uint8_t sealed;                     /* a carrier could not be made: no more are made (those made serve) */
    uint8_t closing;                    /* the accelerator stops: no open enters, no carrier is added */
    struct nvga_rmc_stats st;
};

/* What the opens need from IOKit, NVGRM and the table's lock. Every int is 1 for success, 0 for failure. */
struct nvga_rmc_ops {
    void *ctx;
    void (*lock)(void *ctx);
    void (*unlock)(void *ctx);
    void (*wake)(void *ctx);            /* under the lock: wakes the closer that waits for inflight to reach 0 */
    void *(*find_rm)(void *ctx);        /* the RM service of this GPU, retained, or NULL */
    void (*put_rm)(void *ctx, void *rm);
    /* The RM's user client for `task` and RM kind `kind`, initialised with initWithTask and neither attached nor
     * started (spec 02 §2 step 2): an IOReturn, and *uc. */
    uint32_t (*new_client)(void *ctx, void *rm, void *task, void *security, uint32_t kind, void **uc);
    int (*attach)(void *ctx, void *uc, void *carrier);
    int (*start)(void *ctx, void *uc, void *carrier);
    void (*detach)(void *ctx, void *uc, void *carrier);
    void (*release)(void *ctx, void *uc);
};

/* The table's life. init: empty, open. add_carrier: 1 when kept; 0 (not kept) when NULL, full, sealed or closing.
 * seal: a carrier failed to be made, keep those made and make no more. Called by the kext under its lock (add, seal)
 * or before the table is shared (init). */
void nvga_rmc_init(struct nvga_rmc *s);
int nvga_rmc_add_carrier(struct nvga_rmc *s, void *carrier);
void nvga_rmc_seal(struct nvga_rmc *s);

/* Under the lock. The next carrier in turn among those made (NULL when none); the turn moves on either way. */
void *nvga_rmc_pick(struct nvga_rmc *s);

/* Under the lock. enter: 0 when closing, else counts an open in flight. leave: ends it; 1 when the table is closing
 * and this was the last open in flight (the caller wakes the closer). close: no open enters from now on; 1 when none
 * is in flight (else wait for leave's wake-up and test nvga_rmc_drained). take: once drained, moves the carriers to
 * out[NVGA_RMC_CARRIERS] and returns their number; the table is empty and stays closed. */
int nvga_rmc_enter(struct nvga_rmc *s);
int nvga_rmc_leave(struct nvga_rmc *s);
int nvga_rmc_close(struct nvga_rmc *s);
int nvga_rmc_drained(const struct nvga_rmc *s);
uint32_t nvga_rmc_take(struct nvga_rmc *s, void **out);

/* An IOServiceOpen of `type` on the accelerator, spec 02 §2, in its order:
 *   arguments: `type` in the RMT block, a task, a handler; else NVGA_IOR_BAD_ARGUMENT (nothing done)
 *   the accelerator stopping: NVGA_IOR_NOT_ATTACHED
 *   1. the RM service of this GPU; none: NVGA_IOR_NOT_ATTACHED
 *   2. the RM's user client for (task, RM kind); the RM's error is returned as it is (an object it gave anyway is
 *      released); success without an object: NVGA_IOR_NO_RESOURCES
 *   3. the next carrier in turn; none: release the client, NVGA_IOR_NO_RESOURCES
 *   4. attach to the carrier; failure: release, NVGA_IOR_INTERNAL_ERROR
 *   5. start on the carrier; failure: detach, release, NVGA_IOR_INTERNAL_ERROR
 *   6. *handler = the client (its reference goes to IOKit), NVGA_IOR_SUCCESS
 * *handler is NULL on every failure. The lock is held only around the table (enter, pick, leave), never across a call
 * to the RM or IOKit. */
uint32_t nvga_rmc_open(struct nvga_rmc *s, const struct nvga_rmc_ops *o, void *task, void *security, uint32_t type,
                       void **handler);

#ifdef __cplusplus
}
#endif
#endif
