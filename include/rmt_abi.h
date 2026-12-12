/* SPDX-License-Identifier: Apache-2.0
 *
 * RMT (RM Transport) v1, DRAFT: what xnu-nvg needs from any XNU kernel driver for the GPU. The kernel is a transport
 * for NVIDIA's resource manager, not a user-mode driver: it carries RM escapes, mappings, process memory and events,
 * and knows nothing of Vulkan or Metal. Design: metal/docs/04-contrato-xnu-nvg-kernel.md.
 *
 * Adapters:
 *   legacy-v0    the reference driver's NVRM.kext (IOService "NVRM"; user-client selectors 1, 2, 6, 7, 8 and clientMemoryForType),
 *               which xnu-nvg uses today through native/nvrm_backend.c.
 *   xnvg-v1     our own kernel NVGRM (kernel/xnu, IOService "XnuNvgRM", user client XnuNvgRMT selectors 0-5),
 *               native/rmt_xnvg.c; nvrm_backend.c selects it when that service is registered (K1 boot).
 *
 * This header holds the parts that are pure data and can be checked on any host: operation numbers, capability bits
 * and the allowlist of Linux RM ioctls the in-process guest ABI accepts today (native/guest_entry.c). The adapter
 * function table is implemented by native/rmt_legacy.c (legacy-v0), next to nvrm_backend.c until vfd switches to it. */
#ifndef RMT_ABI_H
#define RMT_ABI_H
#include <stddef.h>
#include <stdint.h>

#define RMT_VERSION_MAJOR 1u
#define RMT_VERSION_MINOR 1u   /* 1.1: R5 takes flags (read-only, page-rounded length) */

/* Operations R1-R11 of the design. */
enum rmt_op {
    RMT_OP_OPEN = 1,            /* R1  control or device connection                         [in use, legacy-v0]      */
    RMT_OP_CAPS = 2,            /* R2  version, bits, RM/GSP version, PCI id                 [in use]                */
    RMT_OP_RM = 3,              /* R3  RM escape from the allowlist                          [in use]                */
    RMT_OP_CLIENT_INDEX = 4,    /* R4  the connection's index for RM (Linux: the fd)         [in use]                */
    RMT_OP_MAP = 5,             /* R5  RM memory into the process; forget token on unmap      [in use]                */
    RMT_OP_LOCK_PAGES = 6,      /* R6  process pages visible to the GPU (ALLOC_OS_DESCRIPTOR) [in use, inside R3]     */
    RMT_OP_EVENT_WAIT = 7,      /* R7  per-connection OS event count + reason                [in use]                */
    RMT_OP_HEALTH = 8,          /* R8  power state, Xid count and per-event code and channel  [ref: NVK only]        */
    RMT_OP_SURFACE_SHARE = 9,   /* R9  IOSurface VRAM object into this client                 [ref: NVK only, 0xE2]  */
    RMT_OP_SURFACE_FENCE = 10,  /* R10 write holds on IOSurfaces                              [ref: NVK only, sel 12]*/
    RMT_OP_TELEMETRY = 11       /* R11 clocks, power, temperature, utilisation, VRAM          [ref: sel 14, unused]  */
};

/* Capability bits an adapter reports through RMT_OP_CAPS. */
#define RMT_CAP_EVENT_REASON   0x0001u   /* R7 says why it returned (legacy-v0: selector 7 bit 1)                     */
#define RMT_CAP_TOKEN_MAP      0x0002u   /* R5 by token (legacy-v0: selector 7 bit 0)                                 */
#define RMT_CAP_HEALTH         0x0004u
#define RMT_CAP_SURFACE_SHARE  0x0008u
#define RMT_CAP_SURFACE_FENCE  0x0010u
#define RMT_CAP_TELEMETRY      0x0020u
#define RMT_CAP_ESC_ALLOWLIST  0x0040u   /* the kernel itself rejects escapes outside rmt_ioctls[] (legacy-v0: no)     */

/* Linux ioctl encoding of the RM device files ('F' = 0x46). xnu-nvg receives these from NVIDIA's libraries and
 * forwards them as escapes; nothing here is Darwin ioctl encoding. */
#define RMT_IOC_NR(req)   ((uint32_t)((req) & 0xffu))
#define RMT_IOC_TYPE(req) ((uint32_t)(((req) >> 8) & 0xffu))
#define RMT_IOC_SIZE(req) ((uint32_t)(((req) >> 16) & 0x3fffu))
#define RMT_IOC_DIR(req)  ((uint32_t)(((req) >> 30) & 0x3u))
#define RMT_IOC_RM_TYPE   0x46u

enum rmt_ioctl_kind {
    RMT_IOCTL_RM = 1,           /* passed to RM as an escape                      */
    RMT_IOCTL_OS = 2,           /* OS-level (registration, version, events, NUMA) */
    RMT_IOCTL_VARIABLE = 4      /* size is a multiple of an element (card info)   */
};
struct rmt_ioctl {
    uint64_t request;           /* full Linux request number; for RMT_IOCTL_VARIABLE, the size bits are 0 */
    uint32_t escape;            /* RMT_IOC_NR(request), stated explicitly */
    uint32_t size;              /* exact argument size in bytes; element size for RMT_IOCTL_VARIABLE */
    uint32_t kind;
    const char *name;
};
extern const struct rmt_ioctl rmt_ioctls[];
extern const size_t rmt_ioctl_count;
/* 1 when `request` is on the allowlist with its exact size (or a valid multiple for a variable one), else 0. */
int rmt_ioctl_allowed(uint64_t request);
const struct rmt_ioctl *rmt_ioctl_find(uint64_t request);

/* Flags for R5 (map). Without RMT_MAP_PAGE_ROUNDED the kernel mapping must be exactly `length` bytes; with it, the
 * length rounded up to 4 KiB is also accepted. Any other mapping size is undone before the call returns. */
#define RMT_MAP_READ_ONLY      0x0001u
#define RMT_MAP_PAGE_ROUNDED   0x0002u
#define RMT_MAP_FLAGS          (RMT_MAP_READ_ONLY | RMT_MAP_PAGE_ROUNDED)

/* Adapter function table (legacy-v0 and nvg-kernel implement it; vfd will call only this). Errors are positive Linux
 * errno, as everywhere in vfd. */
struct rmt_caps { uint32_t version_major, version_minor, bits, gpu_count, pci_vendor, pci_device; char rm_version[64]; };
struct rmt_adapter {
    const char *name;                                                       /* "legacy-v0" */
    int (*open)(void *ctx, int device, uintptr_t *conn);
    int (*close)(void *ctx, uintptr_t conn);
    int (*caps)(void *ctx, uintptr_t conn, struct rmt_caps *out);
    int (*rm)(void *ctx, uintptr_t conn, uint32_t escape, void *arg, size_t size);
    int (*client_index)(void *ctx, uintptr_t conn, uint32_t *out);
    int (*map)(void *ctx, uintptr_t conn, uint32_t token, uint64_t length, uint32_t flags, uint64_t *address);
    int (*unmap)(void *ctx, uintptr_t conn, uint32_t token, uint64_t address, uint64_t length);
    int (*event_wait)(void *ctx, uintptr_t conn, uint32_t seen, uint32_t timeout_us, uint32_t *count, uint32_t *reason);
    int (*health)(void *ctx, uintptr_t conn, void *out, size_t size);          /* NULL until RMT_CAP_HEALTH */
    int (*surface_share)(void *ctx, uintptr_t conn, void *esc, size_t size);   /* NULL until RMT_CAP_SURFACE_SHARE */
    int (*surface_fence)(void *ctx, uintptr_t conn, void *req, size_t size);   /* NULL until RMT_CAP_SURFACE_FENCE */
    int (*telemetry)(void *ctx, uintptr_t conn, void *out, size_t size);       /* NULL until RMT_CAP_TELEMETRY */
};
/* legacy-v0 (native/rmt_legacy.c). rmt_legacy_escape_entry is the allowlist check the adapter applies to every escape
 * (pure data, any host); rmt_legacy_v0 exists on macOS only. */
const struct rmt_ioctl *rmt_escape_entry(uint32_t escape, size_t size);
const struct rmt_ioctl *rmt_legacy_escape_entry(uint32_t escape, size_t size); /* historical comparison adapter */
/* Optional ctx for legacy-v0 calls: on a kernel failure the adapter stores the IOKit status here (diagnostics only). */
struct rmt_io_ctx { uint32_t status; }; /* production transport diagnostics */
struct rmt_legacy_ctx { uint32_t status; }; /* historical comparison ABI */
/* xnvg-v1's event count (native/rmt_xnvg.c, any host): XnuNvgRMT's wait returns 0 (an event, which the wait consumes),
 * 1 (interrupted) or 2 (timed out) in *result; the adapter keeps legacy-v0's count model over it, one count per
 * connection. forget: on close. */
typedef int (*rmt_xnvg_kernel_wait_fn)(void *ctx, uintptr_t conn, uint64_t timeout_ns, uint64_t *result);
int rmt_xnvg_count_wait(void *ctx, uintptr_t conn, uint32_t seen, uint32_t timeout_us, uint32_t *count,
                        rmt_xnvg_kernel_wait_fn wait);
void rmt_xnvg_count_forget(uintptr_t conn);
#ifdef __APPLE__
extern const struct rmt_adapter rmt_legacy_v0;
/* The raw selector-7 word of the reference driver's kext (bit 0 token map, bit 1 event reason), which vfd hands to its callers
 * unchanged. Specific to legacy-v0: other adapters report the same through caps(). */
int rmt_legacy_caps_word(void *ctx, uintptr_t conn, uint64_t *word);
/* xnvg-v1 (native/rmt_xnvg.c). Uses struct rmt_legacy_ctx for the IOKit status too. present: exactly one XnuNvgRM
 * service. caps_word: the same layout as legacy-v0's selector-7 word (bit 0 map, bit 1 event reason). */
extern const struct rmt_adapter rmt_xnvg_v1;
int rmt_xnvg_present(void);
int rmt_xnvg_service_count(void); /* -1 query error, otherwise matching-service count */
int rmt_xnvg_caps_word(void *ctx, uintptr_t conn, uint64_t *word);
int rmt_xnvg_caps_raw(void *ctx, uintptr_t conn, uint64_t out[3]);
#endif
#endif
