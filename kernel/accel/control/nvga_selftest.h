/* SPDX-License-Identifier: Apache-2.0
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

#endif
