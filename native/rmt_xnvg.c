/* SPDX-License-Identifier: GPL-3.0-only
 *
 * RMT adapter xnvg-v1 (K1, 2508c38b:docs/historico/diseno/K1-primer-arranque.md): the RMT operations over our own kernel, NVGRM
 * (kernel/xnu: NVIDIA's RM 620.70.06 + the XNU layer + the XnuNvgRMT user client). The only RMT adapter (legacy-v0 removed 19-dic, PC4)
 * (struct rmt_adapter in include/rmt_abi.h), so vfd and every probe built on native/nvrm_backend.c run unchanged on
 * either kernel. nvrm_backend.c picks this adapter when the XnuNvgRM service is registered (only in the K1 boot).
 *
 * XnuNvgRMT user client (kernel/xnu/kpi/nvxnu_userclient.cpp), scalars only:
 *   open type 0 control (/dev/nvidiactl), type 1 GPU (/dev/nvidia0)
 *   selector 0  caps         out: version major, version minor, bits
 *   selector 1  rm           in: escape, user address, size        out: positive Linux errno, 0 ok
 *   selector 2  client index out: index (the "fd" the RM knows)
 *   selector 3  event wait   in: timeout in ns                     out: 0 event queued, 1 interrupted, 2 timed out
 *   selector 4  map          in: length, flags (RMT_MAP_*)          out: errno, address
 *   selector 5  unmap        in: address                           out: errno
 *
 * Mapping (R5) is Linux's mmap of the connection: it maps what the last RM map escape naming this connection's index
 * validated. That is the order the removed legacy-v0 token mapping used (escape with fd = index, then map on that
 * connection), so the backend's token is accepted and not needed.
 *
 * Rules: no escape outside rmt_ioctls[] reaches the kernel; errors are positive Linux errno; nothing runs
 * as root; nothing is emulated when the kernel lacks it (surface share and fences stay NULL). */
#include "nvg_root.h"
#include <stdlib.h>
#include "../include/rmt_abi.h"
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include "nvg_note.h"   /* refusals reach the unified log too */
#include <string.h>

/* --- event counts (any host; native/tests/test_rmt_xnvg_count.c) ---------------------------------------------------------
 *
 * XnuNvgRMT's event wait is Linux's poll on the file: it returns 0 once an event is queued or the file's dataless
 * flag is up, and a 0 return lowers that flag (nvxnu_file_wait_event, as nvidia_poll reporting it). The backend speaks
 * the count model the removed legacy-v0 adapter had, where a wait never consumes: vfd samples the count with timeout 0, sleeps with the
 * count it saw, and samples again after the sleep. Mapped as "a 0 return is seen + 1", the sleep that was woken
 * lowered the flag and the sample after it found nothing, so the poll slept again until its deadline: every fence
 * wait that went to sleep before the GPU finished took the ICD's whole 10 ms poll timeout (K1 boot 12, lat12: 64 of
 * 300 submits, p90 10.17 ms, with the GPU done in 0.013 ms).
 *
 * The count is now the adapter's, per connection: each 0 return of the kernel adds one, and stays added. A wait
 * whose `seen` is behind it returns at once without asking the kernel, as the old legacy-v0 count did, so the event the
 * kernel handed to a sleep is reported by the next sample. Nothing is synthesized: the count moves only on a kernel
 * 0 return. */
#define XNVG_EVENT_CONNS 1024u   /* event files open at once in one process; a wait past that is refused (ENOMEM) */
static struct { uintptr_t conn; uint32_t count; } xnvg_counts[XNVG_EVENT_CONNS];
static pthread_mutex_t xnvg_counts_lock = PTHREAD_MUTEX_INITIALIZER;

/* The slot of `conn`, made when `add`; XNVG_EVENT_CONNS when there is none. Called with the lock held. */
static unsigned xnvg_count_slot(uintptr_t conn, int add) {
    unsigned free_slot = XNVG_EVENT_CONNS;
    for (unsigned i = 0; i < XNVG_EVENT_CONNS; i++) {
        if (xnvg_counts[i].conn == conn) return i;
        if (!xnvg_counts[i].conn && free_slot == XNVG_EVENT_CONNS) free_slot = i;
    }
    if (add && free_slot < XNVG_EVENT_CONNS) {
        xnvg_counts[free_slot].conn = conn;
        xnvg_counts[free_slot].count = 0;
    }
    return add ? free_slot : XNVG_EVENT_CONNS;
}

int rmt_xnvg_count_wait(void *ctx, uintptr_t conn, uint32_t seen, uint32_t timeout_us, uint32_t *count,
                        rmt_xnvg_kernel_wait_fn wait) {
    if (!conn || !count || !wait) return EINVAL;
    pthread_mutex_lock(&xnvg_counts_lock);
    unsigned i = xnvg_count_slot(conn, 1);
    uint32_t now = i < XNVG_EVENT_CONNS ? xnvg_counts[i].count : 0;
    pthread_mutex_unlock(&xnvg_counts_lock);
    if (i == XNVG_EVENT_CONNS) {
        static int told;
        if (!told) {
            told = 1;
            fprintf(stderr, "NVG_XNVG_EVENT_TABLE_FULL conns=%u\n", XNVG_EVENT_CONNS);
        }
        return ENOMEM;
    }
    if (now != seen) {                                   /* the kernel already handed over an event not yet reported */
        *count = now;
        return 0;
    }
    uint64_t result = 0;
    int rc = wait(ctx, conn, (uint64_t)timeout_us * 1000u, &result);
    if (rc) return rc;
    if (result > 2) return EIO;
    pthread_mutex_lock(&xnvg_counts_lock);
    if (xnvg_counts[i].conn != conn) {                   /* closed while it slept */
        pthread_mutex_unlock(&xnvg_counts_lock);
        return EBADF;
    }
    if (result == 0) xnvg_counts[i].count++;
    *count = xnvg_counts[i].count;
    pthread_mutex_unlock(&xnvg_counts_lock);
    return result == 1 ? EINTR : 0;
}

void rmt_xnvg_count_forget(uintptr_t conn) {
    if (!conn) return;
    pthread_mutex_lock(&xnvg_counts_lock);
    unsigned i = xnvg_count_slot(conn, 0);
    if (i < XNVG_EVENT_CONNS) {
        xnvg_counts[i].conn = 0;
        xnvg_counts[i].count = 0;
    }
    pthread_mutex_unlock(&xnvg_counts_lock);
}

#ifdef __APPLE__
#include <IOKit/IOKitLib.h>
#include <mach/mach.h>
#include <stdatomic.h>
#include <unistd.h>

#define XNVG_SEL_CAPS 0u
#define XNVG_SEL_RM 1u
#define XNVG_SEL_INDEX 2u
#define XNVG_SEL_EVENT_WAIT 3u
#define XNVG_SEL_MAP 4u
#define XNVG_SEL_UNMAP 5u
/* the event wait under a number Safari's GPU-process sandbox lets through (WebKit's message filter on IOAccelerator
 * user clients does not pass 3); a kernel without it answers kIOReturnUnsupported and 3 is used from then on */
#define XNVG_SEL_EVENT_WAIT_SANDBOX 264u
#define XNVG_ESC_CHECK_VERSION 210u
#define XNVG_ESC_CARD_INFO 200u
#define XNVG_VERSION_QUERY 50u   /* '2': NV_RM_API_VERSION_CMD_QUERY */

static int note(void *ctx, kern_return_t kr, int rc) {
    if (ctx) ((struct rmt_io_ctx *)ctx)->status = (uint32_t)kr;
    return rc;
}

/* 1 when exactly one XnuNvgRM service is registered: the independent K1 boot (xnvg=1). */
int rmt_xnvg_service_count(void) {
    io_iterator_t it = IO_OBJECT_NULL;
    if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("XnuNvgRM"), &it) != KERN_SUCCESS)
        return -1;
    int n = 0;
    for (io_service_t s; (s = IOIteratorNext(it)); n++) IOObjectRelease(s);
    IOObjectRelease(it);
    return n;
}
int rmt_xnvg_present(void) { return rmt_xnvg_service_count() == 1; }

/* NVGA's RMT open type (kernel/accel/include/nvga_abi.h NVGA_UC_RMT_KIND, ABI 1.4) */
#define XNVG_NVGA_RMT_KIND(device) (0x4e470100u + (device))

static int xnvg_open(void *ctx, int device, uintptr_t *conn) {
    if (!conn || (device != 0 && device != 1)) return EINVAL;
    if (nvg_root_refused()) return EACCES;
    io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("XnuNvgRM"));
    if (!svc) return ENODEV;
    if (!rmt_xnvg_present()) { IOObjectRelease(svc); return ENODEV; }   /* exactly one GPU service */
    io_connect_t c = IO_OBJECT_NULL;
    /* The sandbox admits the IOAccel family's user clients only (WindowServer, NotificationCenter, the apps it composes
     * deny "iokit-open-user-client XnuNvgRMT"), and each refused try is logged by the sandbox (about 95 per instance
     * in the 24H241 K1). NVGA (0.6.0) offers the same RM connection as NVGARMTClient, an IOAccelSharedUserClient2 that
     * forwards to a real XnuNvgRMT (nvgRmNewClient): same selectors, same RM. So that door is tried FIRST whenever the
     * accelerator exists, and XnuNvgRMT directly only when it is missing or refuses (the independent boots without
     * NVGAccelerator, and the tools). Open type: NVGA_UC_RMT_KIND(device), 0x4e470100 control, 0x4e470101 GPU. */
    kern_return_t kr = KERN_FAILURE;
    const char *direct_first = getenv("NVG_RMT_DIRECT_FIRST");   /* the old order, for the K1 tools if the NVGA door misbehaves */
    io_service_t acc = (direct_first && *direct_first && *direct_first != '0') ? IO_OBJECT_NULL
        : IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
    if (acc) {
        kern_return_t kr2 = IOServiceOpen(acc, mach_task_self(), XNVG_NVGA_RMT_KIND((uint32_t)device), &c);
        IOObjectRelease(acc);
        if (kr2 != KERN_SUCCESS) c = IO_OBJECT_NULL;
    }
    if (c == IO_OBJECT_NULL) {
        kr = IOServiceOpen(svc, mach_task_self(), (uint32_t)device, &c);
        if (kr != KERN_SUCCESS || c == IO_OBJECT_NULL) { IOObjectRelease(svc); return note(ctx, kr, EACCES); }
    }
    IOObjectRelease(svc);
    *conn = (uintptr_t)c;
    return 0;
}

static int xnvg_close(void *ctx, uintptr_t conn) {
    if (!conn) return EINVAL;
    rmt_xnvg_count_forget(conn);                                 /* a later connection may get the same port name */
    kern_return_t kr = IOServiceClose((io_connect_t)conn);
    return kr == KERN_SUCCESS ? 0 : note(ctx, kr, EIO);
}

static int xnvg_rm(void *ctx, uintptr_t conn, uint32_t escape, void *arg, size_t size) {
    if (!conn || !arg) return EINVAL;
    if (!rmt_escape_entry(escape, size)) return EPERM;     /* the same allowlist: never reaches the kernel */
    uint64_t in[3] = { escape, (uint64_t)(uintptr_t)arg, size }, err = 0;
    uint32_t n = 1;
    kern_return_t kr = IOConnectCallScalarMethod((io_connect_t)conn, XNVG_SEL_RM, in, 3, &err, &n);
    if (kr != KERN_SUCCESS || n != 1) return note(ctx, kr, EIO);
    return err > 255 ? EIO : (int)err;                           /* the kernel's Linux errno, as ioctl gives it */
}

static int xnvg_client_index(void *ctx, uintptr_t conn, uint32_t *out) {
    uint64_t value = 0;
    uint32_t n = 1;
    if (!out) return EINVAL;
    kern_return_t kr = IOConnectCallScalarMethod((io_connect_t)conn, XNVG_SEL_INDEX, NULL, 0, &value, &n);
    if (kr != KERN_SUCCESS || n != 1 || value > INT32_MAX) return note(ctx, kr, EIO);
    *out = (uint32_t)value;
    return 0;
}

int rmt_xnvg_caps_raw(void *ctx, uintptr_t conn, uint64_t out[3]) {
    uint32_t n = 3;
    if (!conn || !out) return EINVAL;
    kern_return_t kr = IOConnectCallScalarMethod((io_connect_t)conn, XNVG_SEL_CAPS, NULL, 0, out, &n);
    return kr == KERN_SUCCESS && n == 3 ? 0 : note(ctx, kr, EIO);
}

/* The word nvrm_backend.c reads (the old selector-7 layout): bit 0, R5 maps after a map escape (native here);
 * bit 1, event waits report a reason (not offered by XnuNvgRMT 1.1). */
int rmt_xnvg_caps_word(void *ctx, uintptr_t conn, uint64_t *word) {
    uint64_t raw[3] = { 0 };
    if (!word) return EINVAL;
    int rc = rmt_xnvg_caps_raw(ctx, conn, raw);
    if (rc) return rc;
    if (raw[0] != 1) return EPROTO;                              /* RMT major version 1 only */
    *word = 1u | ((raw[2] & RMT_CAP_EVENT_REASON) ? 2u : 0u);
    return 0;
}

static int xnvg_caps(void *ctx, uintptr_t conn, struct rmt_caps *out) {
    if (!out) return EINVAL;
    memset(out, 0, sizeof *out);
    uint64_t raw[3] = { 0 };
    int rc = rmt_xnvg_caps_raw(ctx, conn, raw);
    if (rc) return rc;
    out->version_major = (uint32_t)raw[0];
    out->version_minor = (uint32_t)raw[1];
    out->bits = (uint32_t)raw[2];
    struct { uint32_t cmd, reply; char version[64]; } v = { XNVG_VERSION_QUERY, 0, { 0 } };
    if ((rc = xnvg_rm(ctx, conn, XNVG_ESC_CHECK_VERSION, &v, sizeof v))) return rc;
    memcpy(out->rm_version, v.version, sizeof out->rm_version - 1);
    uint8_t card[72];
    memset(card, 0, sizeof card);
    if ((rc = xnvg_rm(ctx, conn, XNVG_ESC_CARD_INFO, card, sizeof card))) return rc;
    if (card[0]) {
        out->gpu_count = 1;
        out->pci_vendor = (uint32_t)card[12] | (uint32_t)card[13] << 8;
        out->pci_device = (uint32_t)card[14] | (uint32_t)card[15] << 8;
    }
    return 0;
}

static int xnvg_map(void *ctx, uintptr_t conn, uint32_t token, uint64_t length, uint32_t flags, uint64_t *address) {
    (void)token;
    if (!conn || !address || !length || (flags & ~RMT_MAP_FLAGS) || length > UINT64_MAX - 4095u) return EINVAL;
    uint64_t in[2] = { length, flags }, out[2] = { 0, 0 };
    uint32_t n = 2;
    kern_return_t kr = IOConnectCallScalarMethod((io_connect_t)conn, XNVG_SEL_MAP, in, 2, out, &n);
    if (kr != KERN_SUCCESS || n != 2) return note(ctx, kr, EIO);
    if (out[0]) return out[0] > 255 ? EIO : (int)out[0];
    if (!out[1] || out[1] > UINTPTR_MAX - ((length + 4095u) & ~UINT64_C(4095))) return EIO;
    *address = out[1];
    return 0;
}

static int xnvg_unmap(void *ctx, uintptr_t conn, uint32_t token, uint64_t address, uint64_t length) {
    (void)token;
    (void)length;
    if (!conn || !address) return EINVAL;
    uint64_t in = address, err = 0;
    uint32_t n = 1;
    kern_return_t kr = IOConnectCallScalarMethod((io_connect_t)conn, XNVG_SEL_UNMAP, &in, 1, &err, &n);
    if (kr != KERN_SUCCESS || n != 1) return note(ctx, kr, EIO);
    return err > 255 ? EIO : (int)err;
}

/* XnuNvgRMT waits until an event is queued on the connection (Linux's poll on the fd), not on a count: the count is
 * the adapter's (rmt_xnvg_count_wait, above). The caller then reads a queued event with the RM's own escape, as on
 * Linux. */
static int xnvg_kernel_wait(void *ctx, uintptr_t conn, uint64_t timeout_ns, uint64_t *result) {
    static _Atomic int plain;   /* 1: this kernel has no sandbox number */
    uint32_t n = 1;
    kern_return_t kr = KERN_FAILURE;
    if (!atomic_load_explicit(&plain, memory_order_relaxed)) {
        kr = IOConnectCallScalarMethod((io_connect_t)conn, XNVG_SEL_EVENT_WAIT_SANDBOX, &timeout_ns, 1, result, &n);
        if (kr == kIOReturnUnsupported) atomic_store_explicit(&plain, 1, memory_order_relaxed);
    }
    if (atomic_load_explicit(&plain, memory_order_relaxed)) {
        n = 1;
        kr = IOConnectCallScalarMethod((io_connect_t)conn, XNVG_SEL_EVENT_WAIT, &timeout_ns, 1, result, &n);
    }
    return kr == KERN_SUCCESS && n == 1 ? 0 : note(ctx, kr, EIO);
}

static int xnvg_event_wait(void *ctx, uintptr_t conn, uint32_t seen, uint32_t timeout_us, uint32_t *count,
                           uint32_t *reason) {
    if (!count) return EINVAL;
    if (reason) *reason = 0;
    return rmt_xnvg_count_wait(ctx, conn, seen, timeout_us, count, xnvg_kernel_wait);
}

const struct rmt_adapter rmt_xnvg_v1 = {
    .name = "xnvg-v1",
    .open = xnvg_open,
    .close = xnvg_close,
    .caps = xnvg_caps,
    .rm = xnvg_rm,
    .client_index = xnvg_client_index,
    .map = xnvg_map,
    .unmap = xnvg_unmap,
    .event_wait = xnvg_event_wait,
};
#endif
