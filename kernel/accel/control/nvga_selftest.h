/* SPDX-License-Identifier: GPL-3.0-only
 *
 * NVGA fase A3a: the test selectors of NVGAControl (kernel/accel/control), shared by the kext and nvga_ctl. Not part
 * of the NVGA user-client ABI (include/nvga_abi.h): they exist only in the A3a control service, which sits on
 * XnuNvgRM and never on the IOAccelerator path, so they can be dropped when NVGAccelerator itself starts (A4).
 *
 * SELFTEST runs, on the real GPU, every A3 piece that does not need WindowServer or Metal:
 *   1. NVGA's own RM client, device and subdevice (nvga_rm_open, done in start(); its status is reported);
 *   2. video memory: NV01_MEMORY_LOCAL_USER pitch, `mib` MiB;
 *   3. page-on: a kernel buffer with a pattern copied into that memory through BAR1 windows of at most 16 MiB;
 *      page-off: copied back into a second buffer; the two compared byte for byte (first mismatch reported);
 *   4. the grant through the nvga core: a plane of `mib` MiB backed by the pattern buffer, granted to the RM client
 *      `client` (one the calling process allocated through its own XnuNvgRMT connection): the ownership check goes
 *      through NVGRM's connection table, then NV04_SHARE lets that client DUP the memory. The plane stays until
 *      SELFTEST_END, so the caller can DUP it, check it, and see the DUP refused after the revoke;
 *   5. the same grant to client + 1 (not the caller's): must be refused with NVGA_ST_NOT_OWNER, with no RM call.
 * Every status is the RM's or the core's own, never made up; times are mach_absolute_time converted to ns.
 */
#ifndef NVGA_SELFTEST_H
#define NVGA_SELFTEST_H
#include <stdint.h>

#define NVGA_CTL_SERVICE      "NVGAControl"   /* IOService class name                                         */
#define NVGA_SEL_SELFTEST     0x100u          /* in/out: struct nvga_selftest                                 */
#define NVGA_SEL_SELFTEST_END 0x101u          /* no arguments: revoke and free the plane SELFTEST left        */
#define NVGA_SELFTEST_VERSION 1u
#define NVGA_SELFTEST_MAX_MIB 256u
#define NVGA_SELFTEST_SURFACE 0x4e474131u     /* the plane's surface id in the core ('NGA1')                  */

struct nvga_selftest {
    uint32_t version;            /* in: NVGA_SELFTEST_VERSION                                                    */
    uint32_t mib;                /* in: MiB to test (1..NVGA_SELFTEST_MAX_MIB); 40 crosses two 16 MiB windows      */
    uint32_t client;             /* in: the caller's RM client for the grant (0: skip step 4)                     */
    uint32_t open_status;        /* out: nvga_rm_open's status at start()                                         */
    uint32_t gpu_id, device_instance, h_client, pad0;
    uint32_t alloc_status, pageon_status, pageoff_status, free_status;
    uint32_t compare_ok;         /* 1: page-off returned exactly what page-on wrote                               */
    uint32_t grant_status;       /* step 4: the record's status (NVGA_ST_*)                                       */
    uint32_t refuse_status;      /* step 5: must be NVGA_ST_NOT_OWNER                                             */
    uint32_t source_client, source_memory, pad1;
    uint64_t granted_bytes;      /* what the RM allocated (64 KiB multiple)                                       */
    uint64_t first_mismatch;     /* byte offset, or ~0 when compare_ok                                            */
    uint64_t pageon_ns, pageoff_ns, alloc_ns, grant_ns;
    uint64_t block;              /* the grant's block                                                             */
};
_Static_assert(sizeof(struct nvga_selftest) == 128, "nvga_selftest");

/* A4 (D-A12): SELFTEST_CE, the copy engine against BAR1 on the real GPU (rm/nvga_ce.c, 2508c38b:docs/historico/diseno/NVGA-A4-copy-engine.md):
 *   1. the CE channel brought up (nvga_ce_start): classes, engine, staging, callback binding, or the step that failed;
 *   2. the callback path without the GPU: a REGISTER_WAITER on NVGA's timeline, then SET_VALUE from the CPU;
 *   3. `mib` MiB of video memory; pattern A page-on through BAR1, page-off through BAR1 (BAR1 against itself);
 *   4. page-off through the copy engine: must read pattern A (what BAR1 wrote);
 *   5. pattern ~A page-on through the copy engine, page-off through BAR1: must read ~A (what the CE wrote);
 *   6. the counters: submits, waits, and how each wait ended (callback, poll, already reached, timeout).
 * The copy mode is forced per step (nvga_ce_set_mode) and set back to AUTO at the end. Every status is the RM's own. */
#define NVGA_SEL_SELFTEST_CE     0x102u    /* in/out: struct nvga_selftest_ce */
#define NVGA_SELFTEST_CE_VERSION 1u

struct nvga_selftest_ce {
    uint32_t version, mib;                 /* in                                                                      */
    uint32_t open_status, ce_status;       /* nvga_rm_open, nvga_ce_start                                             */
    uint32_t state, init_step, init_status, bound;   /* enum nvga_ce_state; where and why it stopped; callbacks bound */
    uint32_t host_class, ce_class, engine, class_engine_id;
    uint32_t callback_status, alloc_status;
    uint32_t bar1_on_status, bar1_off_status, ce_off_status, ce_on_status, back_status;
    uint32_t compare_bar1, compare_ce_read, compare_ce_write;   /* 1: byte for byte identical                       */
    uint64_t stage_bytes, init_ns, callback_ns;
    uint64_t bar1_on_ns, bar1_off_ns, ce_off_ns, ce_on_ns, back_ns;
    uint64_t first_mismatch;               /* of the first compare that failed, ~0 otherwise                         */
    uint64_t submits, drains, waits, wake_callback, wake_poll, already, timeouts, register_failed, orphans;
};
_Static_assert(sizeof(struct nvga_selftest_ce) == 232, "nvga_selftest_ce");

#endif
