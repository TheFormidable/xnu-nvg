/* SPDX-License-Identifier: GPL-3.0-only
 *
 * nvga_ctl: the A3a check of NVGAControl on the card (K1 boot with nvga=1). macOS user tool, run as root.
 *
 *   nvga_ctl caps
 *   nvga_ctl selftest [MiB]      default 40 (two full 16 MiB BAR1 windows and a partial one)
 *   nvga_ctl metal on|off        A3m: publish (or withdraw) MetalPluginName on NVGAccelerator, after login
 *                                (2508c38b:docs/historico/diseno/NVGA-A3m-metal.md); only processes started afterwards see the Metal device
 *   nvga_ctl surf                A4: real IOSurfaces through NVGAccelerator's own user client, without Metal
 *                                (2508c38b:docs/historico/diseno/NVGA-A4-superficies.md §4); needs NVGAccelerator (nvga=1 nvgaccel=1), not
 *                                NVGAControl
 *   nvga_ctl ce [MiB]            A4: the copy engine against BAR1 (nvga_ctl_ce.c, 2508c38b:docs/historico/diseno/NVGA-A4-copy-engine.md)
 *   nvga_ctl hold                A4: write holds (open, arm by RM handles, NVGA_HOLD_ARM_FD, cancel) on a real
 *                                IOSurface, with a semaphore surface of this process set from the CPU; same needs as surf
 *   nvga_ctl all [options]       P9: publish, surf, hold, cpulock, ce and flip one after another, each in its own
 *                                process, with a verdict per stage and stop conditions (Xid, WindowServer, timeout);
 *                                nvga_ctl_all.c. With sudo for ce and flip
 *   nvga_ctl flip [frames]       A5: two IOSurfaces flipped on the display through NVGAccelerator and NVGFramebuffer,
 *                                then frames released by a semaphore, then back to WindowServer (nvga_ctl_flip.c); root
 *   nvga_ctl present on|off      P8: NVGA's display side armed or disarmed and left so (WindowServer's next login); root
 *
 * selftest, in order (every result is the RM's or NVGA's own status; nothing is assumed):
 *   1. CAPS of NVGAControl.
 *   2. An RM client of this process through its own XnuNvgRMT connections, as libnvidia does on Linux: the GPU
 *      connection (/dev/nvidia0: the RM allocates a device only for a process that has the GPU open,
 *      nv_is_gpu_accessible; K1 found the same, 731f526), then on the control connection ATTACH_GPUS_TO_FD,
 *      NV01_ROOT_CLIENT, NV01_DEVICE_0.
 *   3. SELFTEST: NVGA's video memory, page-on/off through BAR1 and the compare, then the grant of a plane to this
 *      process's client (ownership checked through NVGRM) and the refusal of a grant to a client that is not ours.
 *   4. DUP of NVGA's memory into this process's device (NV04_DUP_OBJECT): the zero-copy import WindowServer and Metal
 *      will do. Freed again.
 *   5. SELFTEST_END (revoke and free), then the same DUP again: it must now be refused.
 * surf, for a 1920x1080 and a 3840x2160 BGRA IOSurface (every check is the kernel's or the RM's own answer):
 *   1. IOSurfaceCreate, filled with pattern A through IOSurfaceLock; NVGA_UC_CONTROL on NVGAccelerator and its CAPS
 *      (A4 announces nothing: caps 0); this process's RM client and device through RMT, as in selftest.
 *   2. SURF_STATE before any grant: the plane is not registered (NO_SURFACE). Refusals: a grant to an RM client that
 *      is not this process's (NOT_OWNER), and of a surface id this process does not hold (NO_SURFACE).
 *   3. SURF_GRANT: NVGA's video memory for the plane, paged on from the IOSurface. DUP into this process's device,
 *      CPU mapping through BAR1 (MAP_MEMORY + RMT map, as k1ladder L4): it must hold pattern A.
 *   4. Pattern B written through that mapping, SURF_DIRTY: SURF_STATE must say the video memory alone is newest.
 *   5. SURF_EXPORT into a new, empty RMT control connection, IMPORT_OBJECT_FROM_FD into this process's client (what
 *      NVGMetal does with VkImportMemoryFdInfoKHR), mapped: it must hold pattern B.
 *   6. The NVGA connection closed: NVGA revokes this task's grants, pages the plane off (its video memory is the newest
 *      copy) and frees it. IOSurfaceLock must then read pattern B, and a new DUP of NVGA's memory must be refused.
 * hold, write holds on a 256x256 IOSurface granted to this process, without Metal or a channel: the semaphore values
 * are set from the CPU with NV_SEMAPHORE_SURFACE_CTRL_CMD_SET_VALUE, which is the RM's own path (and wakes its
 * listeners) just as a GPU release would be seen by the kernel's read:
 *   1. A semaphore surface of this process: subdevice, the RM's layout (GET_SEMAPHORE_SURFACE_LAYOUT), one page of
 *      cached system memory (the RM accepts only PCI memory), NV_SEMAPHORE_SURFACE on it.
 *   2. HOLD OPEN: SURF_STATE says one open hold and not ready. HOLD ARM with this process's RM handles (index 0,
 *      value 5): SET_VALUE 4 leaves it armed and not ready, SET_VALUE 5 makes the plane ready and retires the hold.
 *   3. HOLD OPEN + NVGA_HOLD_ARM_FD: the semaphore surface exported (EXPORT_OBJECT_TO_FD) to a new, empty RMT control
 *      connection, armed by that connection's index (index 1, value 7): ready after SET_VALUE 7.
 *   4. ARM_FD of a connection holding something else (the system memory itself): refused, the hold stays open; then
 *      CANCEL, and the plane is ready again. A connection that is not this process's is never tried (no second task).
 * Exit status 0 only when every step passed.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <IOSurface/IOSurface.h>
#include "nvtypes.h"
#include "nvstatus.h"
#include "nvos.h"
#include "class/cl0000.h"
#include "class/cl0080.h"
#include "class/cl003e.h"
#include "class/cl00da.h"
#include "class/cl2080.h"
#include "ctrl/ctrl00da.h"
#include "ctrl/ctrl2080/ctrl2080fb.h"
#include "nvmisc.h"
#include "ctrl/ctrl0000/ctrl0000unix.h"
#include "nv-ioctl.h"
#include "nv-unix-nvos-params-wrappers.h"
#include "nv_escape.h"
#include "nv-ioctl-numbers.h"
#include "nvga_abi.h"
#include "nvga_selftest.h"

#define RMT_KIND_CONTROL 0u   /* XnuNvgRMT types (kernel/xnu/kpi/nvxnu_userclient.cpp) */
#define RMT_KIND_DEVICE  1u
#define RMT_SEL_RM 1u
#define RMT_SEL_INDEX 2u
#define RMT_SEL_MAP 4u
#define RMT_SEL_UNMAP 5u
#define RMT_MAP_PAGE_ROUNDED 0x2u
#define H_DEVICE 0x4e474301u  /* this tool's handles */
#define H_DUP    0x4e474302u
#define H_IMPORT 0x4e474303u
#define H_SUBDEV 0x4e474304u
#define H_SEMMEM 0x4e474305u
#define H_SEMSURF 0x4e474306u

static int failed;
static void step(const char *what, int ok, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static void step(const char *what, int ok, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    printf("%-5s %-36s ", ok ? "PASS" : "FAIL", what);
    vprintf(fmt, ap);
    printf("\n");
    va_end(ap);
    if (!ok)
        failed++;
}

static io_connect_t open_service(const char *cls, uint32_t type)
{
    io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching(cls));
    if (!s)
        return 0;
    io_connect_t c = 0;
    kern_return_t kr = IOServiceOpen(s, mach_task_self(), type, &c);
    IOObjectRelease(s);
    if (kr != KERN_SUCCESS) {
        fprintf(stderr, "IOServiceOpen(%s, 0x%x): 0x%x\n", cls, type, kr);
        return 0;
    }
    return c;
}

/* One RM escape through XnuNvgRMT: the kernel copies `size` bytes at `arg` in and back, as nvidia_ioctl. Returns the
 * positive Linux errno of the escape itself (0: the escape ran; the RM status is in the record). */
static uint64_t rmt(io_connect_t c, uint32_t escape, void *arg, uint32_t size)
{
    uint64_t in[3] = { escape, (uint64_t) (uintptr_t) arg, size }, out = ~0ull;
    uint32_t n = 1;
    kern_return_t kr = IOConnectCallScalarMethod(c, RMT_SEL_RM, in, 3, &out, &n);
    return kr == KERN_SUCCESS ? out : 0x10000u | (kr & 0xffffu);
}

static uint32_t rm_alloc(io_connect_t c, NvHandle client, NvHandle parent, NvHandle *obj, NvU32 cls, void *p, NvU32 sz)
{
    NVOS21_PARAMETERS a;
    memset(&a, 0, sizeof a);
    a.hRoot = client, a.hObjectParent = parent, a.hObjectNew = *obj, a.hClass = cls;
    a.pAllocParms = NV_PTR_TO_NvP64(p), a.paramsSize = sz;
    uint64_t e = rmt(c, NV_ESC_RM_ALLOC, &a, sizeof a);
    if (e)
        return 0xe0000000u | (uint32_t) e;
    *obj = a.hObjectNew;
    return a.status;
}

static uint32_t rm_free(io_connect_t c, NvHandle client, NvHandle parent, NvHandle obj)
{
    NVOS00_PARAMETERS f;
    memset(&f, 0, sizeof f);
    f.hRoot = client, f.hObjectParent = parent, f.hObjectOld = obj;
    uint64_t e = rmt(c, NV_ESC_RM_FREE, &f, sizeof f);
    return e ? 0xe0000000u | (uint32_t) e : f.status;
}

static uint32_t rm_dup(io_connect_t c, NvHandle client, NvHandle parent, NvHandle obj, NvHandle src_client,
                       NvHandle src_obj)
{
    NVOS55_PARAMETERS d;
    memset(&d, 0, sizeof d);
    d.hClient = client, d.hParent = parent, d.hObject = obj, d.hClientSrc = src_client, d.hObjectSrc = src_obj;
    uint64_t e = rmt(c, NV_ESC_RM_DUP_OBJECT, &d, sizeof d);
    return e ? 0xe0000000u | (uint32_t) e : d.status;
}

static uint32_t rm_control(io_connect_t c, NvHandle client, NvHandle obj, NvU32 cmd, void *p, NvU32 sz)
{
    NVOS54_PARAMETERS k;
    memset(&k, 0, sizeof k);
    k.hClient = client, k.hObject = obj, k.cmd = cmd, k.params = NV_PTR_TO_NvP64(p), k.paramsSize = sz;
    uint64_t e = rmt(c, NV_ESC_RM_CONTROL, &k, sizeof k);
    return e ? 0xe0000000u | (uint32_t) e : k.status;
}

static uint32_t conn_index(io_connect_t c)
{
    uint64_t v = ~0ull;
    uint32_t n = 1;
    kern_return_t kr = IOConnectCallScalarMethod(c, RMT_SEL_INDEX, NULL, 0, &v, &n);
    return kr == KERN_SUCCESS && v <= 0x7fffffffu ? (uint32_t) v : ~0u;
}

/* CPU mapping of an RM memory object as k1ladder maps VRAM: MAP_MEMORY on the control connection naming the GPU
 * connection by its index, then the RMT map on the GPU connection. 0 or the failing status.
 * Each mapping gets a GPU connection of its own, closed by unmap_cpu: as in the selected Linux driver, a file keeps the one
 * mapping context MAP_MEMORY leaves on it until it is closed (os.c _osAddMappingContext; a second one is
 * NV_ERR_STATE_IN_USE, 0x63, 15th K1), and libnvidia opens a new fd for every mapping. The gpu argument is unused. */
struct cpu_map { NvP64 linear; uint64_t addr, bytes; io_connect_t conn; };
static uint32_t map_cpu(io_connect_t ctl, io_connect_t gpu_unused, NvHandle client, NvHandle dev, NvHandle mem,
                        uint64_t bytes, struct cpu_map *m)
{
    (void) gpu_unused;
    io_connect_t gpu = open_service("XnuNvgRM", RMT_KIND_DEVICE);
    if (!gpu)
        return 0xe0000001u;
    nv_ioctl_nvos33_parameters_with_fd p;
    memset(&p, 0, sizeof p);
    p.params.hClient = client, p.params.hDevice = dev, p.params.hMemory = mem, p.params.length = bytes;
    p.fd = (int) conn_index(gpu);
    uint64_t e = rmt(ctl, NV_ESC_RM_MAP_MEMORY, &p, sizeof p);
    if (e || p.params.status) {
        IOServiceClose(gpu);
        return e ? 0xe0000000u | (uint32_t) e : p.params.status;
    }
    uint64_t in[2] = { bytes, RMT_MAP_PAGE_ROUNDED }, out[2] = { 0, 0 };
    uint32_t n = 2;
    kern_return_t kr = IOConnectCallScalarMethod(gpu, RMT_SEL_MAP, in, 2, out, &n);
    if (kr != KERN_SUCCESS || out[0] || !out[1]) {
        NVOS34_PARAMETERS u;
        memset(&u, 0, sizeof u);
        u.hClient = client, u.hDevice = dev, u.hMemory = mem, u.pLinearAddress = p.params.pLinearAddress;
        rmt(ctl, NV_ESC_RM_UNMAP_MEMORY, &u, sizeof u);
        IOServiceClose(gpu);
        return kr != KERN_SUCCESS ? 0xe1000000u | (kr & 0xffffffu) : 0xe0000000u | (uint32_t) (out[0] ? out[0] : 5);
    }
    m->linear = p.params.pLinearAddress, m->addr = out[1], m->bytes = bytes, m->conn = gpu;
    return 0;
}

static void unmap_cpu(io_connect_t ctl, io_connect_t gpu_unused, NvHandle client, NvHandle dev, NvHandle mem,
                      struct cpu_map *m)
{
    (void) gpu_unused;
    uint64_t in = m->addr, err = 0;
    uint32_t n = 1;
    if (m->conn)
        IOConnectCallScalarMethod(m->conn, RMT_SEL_UNMAP, &in, 1, &err, &n);
    NVOS34_PARAMETERS u;
    memset(&u, 0, sizeof u);
    u.hClient = client, u.hDevice = dev, u.hMemory = mem, u.pLinearAddress = m->linear;
    rmt(ctl, NV_ESC_RM_UNMAP_MEMORY, &u, sizeof u);
    if (m->conn)
        IOServiceClose(m->conn);   /* the file's mapping context goes with it */
    memset(m, 0, sizeof *m);
}

static int caps(io_connect_t ctl)
{
    struct nvga_caps c;
    size_t n = sizeof c;
    memset(&c, 0, sizeof c);
    kern_return_t kr = IOConnectCallStructMethod(ctl, NVGA_SEL_CAPS, NULL, 0, &c, &n);
    step("CAPS", kr == KERN_SUCCESS && c.abi_major == NVGA_ABI_MAJOR, "abi %u, kr 0x%x", c.abi_major, kr);
    if (kr == KERN_SUCCESS)
        printf("      pci %04x:%04x caps 0x%x rm %u.%u.%u budget %llu MiB\n", c.pci_vendor, c.pci_device, c.caps,
               c.rm_version[0], c.rm_version[1], c.rm_version[2], (unsigned long long) (c.vram_budget >> 20));
    return kr == KERN_SUCCESS;
}

static double mbps(uint64_t mib, uint64_t ns) { return ns ? (double) mib * 1e9 / (double) ns : 0; }

/* A3m: NVGAccelerator takes {"nvga-metal": bool} from an administrator (NVGAccelerator::setProperties) */
static int metal(const char *how)
{
    int on = !strcmp(how, "on");
    if (!on && strcmp(how, "off")) {
        fprintf(stderr, "usage: nvga_ctl metal on|off\n");
        return 2;
    }
    io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
    if (!s) {
        printf("FAIL  NVGAccelerator no está (¿instalado en el auxKC?, ¿arranque K1 con nvga=1?)\n");
        return 1;
    }
    CFStringRef key = CFStringCreateWithCString(kCFAllocatorDefault, "nvga-metal", kCFStringEncodingUTF8);
    kern_return_t kr = IORegistryEntrySetCFProperty(s, key, on ? kCFBooleanTrue : kCFBooleanFalse);
    CFRelease(key);
    CFTypeRef name = IORegistryEntryCreateCFProperty(s, CFSTR("MetalPluginName"), kCFAllocatorDefault, 0);
    int published = name != NULL;
    if (name)
        CFRelease(name);
    IOObjectRelease(s);
    int ok = kr == KERN_SUCCESS && published == on;
    printf("%s  metal %s: 0x%x, MetalPluginName %s\n", ok ? "PASS" : "FAIL", how, kr, published ? "publicado" : "ausente");
    return ok ? 0 : 1;
}

/* 0.6.34: {"nvga-present": {"plane-pick": n}}: which IOSurface of a display transaction goes on screen (0 the first, 1 the last) */
static int plane_pick(const char *how)
{
    const long n = strtol(how, NULL, 10);
    if ((n != 0 && n != 1) || (how[0] != '0' && how[0] != '1')) {
        fprintf(stderr, "usage: nvga_ctl plane-pick 0|1\n");
        return 2;
    }
    io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("NVGAccelerator"));
    if (!s) {
        printf("FAIL  NVGAccelerator no está\n");
        return 1;
    }
    long long v = n;
    CFNumberRef num = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt64Type, &v);
    const void *k[1] = { CFSTR("plane-pick") }, *vs[1] = { num };
    CFDictionaryRef d = CFDictionaryCreate(kCFAllocatorDefault, k, vs, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    kern_return_t kr = IORegistryEntrySetCFProperty(s, CFSTR("nvga-present"), d);
    CFRelease(d);
    CFRelease(num);
    IOObjectRelease(s);
    printf("%s  plane-pick %lld: 0x%x%s\n", kr == KERN_SUCCESS ? "PASS" : "FAIL", v, kr, kr == kIOReturnNotPrivileged ? " (hace falta root)" : "");
    return kr == KERN_SUCCESS ? 0 : 1;
}

/* ---- surf (A4) ---- */

static uint32_t pat(uint64_t i, uint32_t seed) { uint32_t x = (uint32_t) (i * 0x9e3779b1u) ^ seed; return x ^ (x >> 15); }

/* the first word of `p` (bytes long) that is not pattern `seed`, or ~0 */
static uint64_t mismatch(const volatile uint32_t *p, uint64_t bytes, uint32_t seed)
{
    for (uint64_t i = 0; i < bytes / 4; i++)
        if (p[i] != pat(i, seed))
            return i * 4;
    return ~0ull;
}

static IOSurfaceRef make_surface(uint32_t w, uint32_t h)
{
    CFMutableDictionaryRef d = CFDictionaryCreateMutable(kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks,
                                                         &kCFTypeDictionaryValueCallBacks);
    int32_t v[4] = { (int32_t) w, (int32_t) h, 4, 0x42475241 /* 'BGRA' */ };
    CFStringRef k[4] = { kIOSurfaceWidth, kIOSurfaceHeight, kIOSurfaceBytesPerElement, kIOSurfacePixelFormat };
    for (int i = 0; i < 4; i++) {
        CFNumberRef n = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &v[i]);
        CFDictionarySetValue(d, k[i], n);
        CFRelease(n);
    }
    IOSurfaceRef s = IOSurfaceCreate(d);
    CFRelease(d);
    return s;
}

struct rm_proc { io_connect_t ctl, gpu; NvHandle client, dev; };

/* This process's RM client and device on the GPU, as selftest makes them; gpu_id from CARD_INFO (k1ladder L1). */
static int rm_proc_open(struct rm_proc *r)
{
    memset(r, 0, sizeof *r);
    r->gpu = open_service("XnuNvgRM", RMT_KIND_DEVICE);
    r->ctl = open_service("XnuNvgRM", RMT_KIND_CONTROL);
    step("conexiones RMT (GPU y control)", r->gpu && r->ctl, "%s", "");
    if (!r->gpu || !r->ctl)
        return 0;
    nv_ioctl_card_info_t card[NV_MAX_DEVICES];
    memset(card, 0, sizeof card);
    uint64_t e = rmt(r->ctl, NV_ESC_CARD_INFO, card, sizeof card[0]);
    step("CARD_INFO", e == 0 && card[0].valid, "errno %llu, gpu 0x%x", (unsigned long long) e, card[0].gpu_id);
    if (e || !card[0].valid)
        return 0;
    NvU32 ids[1] = { card[0].gpu_id };
    e = rmt(r->ctl, NV_ESC_ATTACH_GPUS_TO_FD, ids, sizeof ids);
    step("ATTACH_GPUS_TO_FD", e == 0, "errno %llu", (unsigned long long) e);
    uint32_t st = rm_alloc(r->ctl, 0, 0, &r->client, NV01_ROOT_CLIENT, &r->client, sizeof r->client);
    step("cliente RM del proceso", st == NV_OK && r->client, "status 0x%x, cliente 0x%x", st, r->client);
    if (st != NV_OK || !r->client)
        return 0;
    NV0080_ALLOC_PARAMETERS dev;
    memset(&dev, 0, sizeof dev);
    dev.deviceId = 0, dev.hClientShare = r->client;
    r->dev = H_DEVICE;
    st = rm_alloc(r->ctl, r->client, r->client, &r->dev, NV01_DEVICE_0, &dev, sizeof dev);
    step("device del proceso", st == NV_OK, "status 0x%x", st);
    return st == NV_OK;
}

static void rm_proc_close(struct rm_proc *r)
{
    if (r->client)
        rm_free(r->ctl, r->client, r->client, r->client);
    if (r->ctl)
        IOServiceClose(r->ctl);
    if (r->gpu)
        IOServiceClose(r->gpu);
    memset(r, 0, sizeof *r);
}

static uint32_t surf_call(io_connect_t c, uint32_t sel, void *rec, size_t size)
{
    size_t n = size;
    kern_return_t kr = IOConnectCallStructMethod(c, sel, rec, size, rec, &n);
    return kr == KERN_SUCCESS && n == size ? 0 : (uint32_t) kr | 1u;
}

static void surf_one(struct rm_proc *r, uint32_t w, uint32_t h)
{
    printf("---- IOSurface %ux%u BGRA\n", w, h);
    IOSurfaceRef s = make_surface(w, h);
    step("IOSurfaceCreate", s != NULL, "%s", "");
    if (!s)
        return;
    uint32_t id = IOSurfaceGetID(s);
    uint64_t bytes = IOSurfaceGetAllocSize(s);
    const uint32_t A = 0x4e474141u, B = 0x4e474142u;
    IOSurfaceLock(s, 0, NULL);
    volatile uint32_t *base = IOSurfaceGetBaseAddress(s);
    for (uint64_t i = 0; i < bytes / 4; i++)
        base[i] = pat(i, A);
    IOSurfaceUnlock(s, 0, NULL);
    printf("      id %u, %llu bytes, %zu bytes por fila\n", id, (unsigned long long) bytes, IOSurfaceGetBytesPerRow(s));

    io_connect_t nv = open_service("NVGAccelerator", NVGA_UC_CONTROL);
    step("cliente NVGA en NVGAccelerator", nv != 0, "%s", "");
    if (!nv) {
        CFRelease(s);
        return;
    }
    caps(nv);

    struct nvga_surf_state st;
    memset(&st, 0, sizeof st);
    st.surface = id;
    uint32_t kr = surf_call(nv, NVGA_SEL_SURF_STATE, &st, sizeof st);
    step("SURF_STATE antes del grant", !kr && st.status == NVGA_ST_NO_SURFACE, "kr 0x%x, status 0x%x", kr, st.status);

    struct nvga_surf_share g;
    memset(&g, 0, sizeof g);
    g.version = NVGA_SURF_SHARE_VERSION, g.surface = id, g.client = r->client + 1, g.size = bytes;
    kr = surf_call(nv, NVGA_SEL_SURF_GRANT, &g, sizeof g);
    step("grant a un cliente ajeno rechazado", !kr && g.status == NVGA_ST_NOT_OWNER, "kr 0x%x, status 0x%x", kr, g.status);
    memset(&g, 0, sizeof g);
    g.version = NVGA_SURF_SHARE_VERSION, g.surface = 0x7ffffff0u, g.client = r->client, g.size = bytes;
    kr = surf_call(nv, NVGA_SEL_SURF_GRANT, &g, sizeof g);
    step("grant de una superficie ajena rechazado", !kr && g.status == NVGA_ST_NO_SURFACE, "kr 0x%x, status 0x%x", kr,
         g.status);

    memset(&g, 0, sizeof g);
    g.version = NVGA_SURF_SHARE_VERSION, g.surface = id, g.client = r->client, g.size = bytes;
    kr = surf_call(nv, NVGA_SEL_SURF_GRANT, &g, sizeof g);
    step("SURF_GRANT", !kr && g.status == NVGA_ST_OK && g.source_memory && g.block && g.size >= bytes,
         "kr 0x%x, status 0x%x, memoria 0x%x/0x%x, %llu bytes, bloque %u", kr, g.status, g.source_client, g.source_memory,
         (unsigned long long) g.size, g.block);
    int granted = !kr && g.status == NVGA_ST_OK;
    struct cpu_map m;
    memset(&m, 0, sizeof m);
    if (granted) {
        uint32_t d = rm_dup(r->ctl, r->client, r->dev, H_DUP, g.source_client, g.source_memory);
        step("DUP de la VRAM del plano", d == NV_OK, "status 0x%x", d);
        uint32_t mp = d == NV_OK ? map_cpu(r->ctl, r->gpu, r->client, r->dev, H_DUP, bytes, &m) : 1;
        step("mapeo BAR1 de la VRAM", mp == 0, "status 0x%x", mp);
        if (!mp) {
            uint64_t bad = mismatch((volatile uint32_t *) (uintptr_t) m.addr, bytes, A);
            step("la VRAM tiene el patrón A (page-on)", bad == ~0ull, "primer error en 0x%llx", (unsigned long long) bad);
            volatile uint32_t *v = (volatile uint32_t *) (uintptr_t) m.addr;
            for (uint64_t i = 0; i < bytes / 4; i++)
                v[i] = pat(i, B);
            __sync_synchronize();
            (void) v[0];   /* a read back through BAR1 flushes the write-combined stores before DIRTY */
            struct nvga_surf_share dd;
            memset(&dd, 0, sizeof dd);
            dd.version = NVGA_SURF_SHARE_VERSION, dd.surface = id, dd.block = g.block;
            kr = surf_call(nv, NVGA_SEL_SURF_DIRTY, &dd, sizeof dd);
            step("SURF_DIRTY", !kr && dd.status == NVGA_ST_OK, "kr 0x%x, status 0x%x", kr, dd.status);
            memset(&st, 0, sizeof st);
            st.surface = id;
            kr = surf_call(nv, NVGA_SEL_SURF_STATE, &st, sizeof st);
            step("SURF_STATE: la VRAM es la copia nueva", !kr && st.status == NVGA_ST_OK && st.valid == NVGA_VALID_VRAM &&
                 st.grants == 1 && st.ready == 1, "status 0x%x, valid %u, grants %u, ready %u", st.status, st.valid,
                 st.grants, st.ready);
            unmap_cpu(r->ctl, r->gpu, r->client, r->dev, H_DUP, &m);
        }
        if (d == NV_OK)
            rm_free(r->ctl, r->client, r->dev, H_DUP);

        /* 5: export into an empty control connection, import into this process's client */
        io_connect_t ex = open_service("XnuNvgRM", RMT_KIND_CONTROL);
        struct nvga_surf_export x;
        memset(&x, 0, sizeof x);
        x.surface = id, x.fd = ex ? (int32_t) conn_index(ex) : -1, x.size = bytes;
        kr = ex ? surf_call(nv, NVGA_SEL_SURF_EXPORT, &x, sizeof x) : 1;
        step("SURF_EXPORT", !kr && x.status == NVGA_ST_OK && x.block == g.block, "kr 0x%x, status 0x%x, conexión %d, bloque %u",
             kr, x.status, x.fd, x.block);
        if (!kr && x.status == NVGA_ST_OK) {
            NV0000_CTRL_OS_UNIX_IMPORT_OBJECT_FROM_FD_PARAMS ip;
            memset(&ip, 0, sizeof ip);
            ip.fd = x.fd;
            ip.object.type = NV0000_CTRL_OS_UNIX_EXPORT_OBJECT_TYPE_RM;
            ip.object.data.rmObject.hDevice = r->dev;
            ip.object.data.rmObject.hParent = r->dev;
            ip.object.data.rmObject.hObject = H_IMPORT;
            uint32_t is = rm_control(r->ctl, r->client, r->client, NV0000_CTRL_CMD_OS_UNIX_IMPORT_OBJECT_FROM_FD, &ip,
                                     sizeof ip);
            step("IMPORT_OBJECT_FROM_FD", is == NV_OK, "status 0x%x", is);
            uint32_t mp = is == NV_OK ? map_cpu(r->ctl, r->gpu, r->client, r->dev, H_IMPORT, bytes, &m) : 1;
            if (is == NV_OK)
                step("mapeo BAR1 de lo importado", mp == 0, "status 0x%x", mp);
            if (!mp) {
                uint64_t bad = mismatch((volatile uint32_t *) (uintptr_t) m.addr, bytes, B);
                step("lo importado tiene el patrón B", bad == ~0ull, "primer error en 0x%llx", (unsigned long long) bad);
                unmap_cpu(r->ctl, r->gpu, r->client, r->dev, H_IMPORT, &m);
            }
            if (is == NV_OK)
                rm_free(r->ctl, r->client, r->dev, H_IMPORT);
        }
        if (ex)
            IOServiceClose(ex);
    }

    /* 6: the NVGA connection goes; the plane is paged off and freed */
    IOServiceClose(nv);
    if (granted) {
        IOSurfaceLock(s, kIOSurfaceLockReadOnly, NULL);
        uint64_t bad = mismatch((volatile uint32_t *) IOSurfaceGetBaseAddress(s), bytes, B);
        IOSurfaceUnlock(s, kIOSurfaceLockReadOnly, NULL);
        step("tras cerrar: la IOSurface tiene el patrón B (page-off)", bad == ~0ull, "primer error en 0x%llx",
             (unsigned long long) bad);
        uint32_t d = rm_dup(r->ctl, r->client, r->dev, H_DUP, g.source_client, g.source_memory);
        step("DUP tras cerrar rechazado", d != NV_OK, "status 0x%x", d);
        if (d == NV_OK)
            rm_free(r->ctl, r->client, r->dev, H_DUP);
    }
    CFRelease(s);
}

static uint32_t hold_call(io_connect_t nv, struct nvga_hold_req *h)
{
    uint32_t kr = surf_call(nv, NVGA_SEL_HOLD, h, sizeof *h);
    return kr ? kr : h->status;
}

static int plane_state(io_connect_t nv, uint32_t id, struct nvga_surf_state *st)
{
    memset(st, 0, sizeof *st);
    st->surface = id;
    return !surf_call(nv, NVGA_SEL_SURF_STATE, st, sizeof *st) && st->status == NVGA_ST_OK;
}

static uint32_t sem_set(struct rm_proc *r, uint64_t index, uint64_t value)
{
    NV_SEMAPHORE_SURFACE_CTRL_SET_VALUE_PARAMS v;
    memset(&v, 0, sizeof v);
    v.index = index, v.newValue = value;
    return rm_control(r->ctl, r->client, H_SEMSURF, NV_SEMAPHORE_SURFACE_CTRL_CMD_SET_VALUE, &v, sizeof v);
}

/* An object of this process exported to a new, empty RMT control connection; *conn is that connection (closed by the
 * caller), its index the return value, or -1. */
static int32_t export_to_conn(struct rm_proc *r, NvHandle parent, NvHandle obj, io_connect_t *conn, uint32_t *status)
{
    *conn = open_service("XnuNvgRM", RMT_KIND_CONTROL);
    if (!*conn) {
        *status = 0xe0000001u;
        return -1;
    }
    NV0000_CTRL_OS_UNIX_EXPORT_OBJECT_TO_FD_PARAMS x;
    memset(&x, 0, sizeof x);
    x.fd = (NvS32) conn_index(*conn);
    x.object.type = NV0000_CTRL_OS_UNIX_EXPORT_OBJECT_TYPE_RM;
    x.object.data.rmObject.hDevice = r->dev;
    x.object.data.rmObject.hParent = parent;
    x.object.data.rmObject.hObject = obj;
    *status = rm_control(r->ctl, r->client, r->client, NV0000_CTRL_CMD_OS_UNIX_EXPORT_OBJECT_TO_FD, &x, sizeof x);
    return *status == NV_OK ? x.fd : -1;
}

static int hold(void)
{
    struct rm_proc r;
    if (!rm_proc_open(&r)) {
        rm_proc_close(&r);
        printf("FAIL: sin cliente RM del proceso\n");
        return 1;
    }
    /* 1: this process's semaphore surface */
    NV2080_ALLOC_PARAMETERS sd;
    memset(&sd, 0, sizeof sd);
    NvHandle hsub = H_SUBDEV, hmem = H_SEMMEM, hsem = H_SEMSURF;
    uint32_t st = rm_alloc(r.ctl, r.client, r.dev, &hsub, NV20_SUBDEVICE_0, &sd, sizeof sd);
    step("subdevice del proceso", st == NV_OK, "status 0x%x", st);
    NV2080_CTRL_FB_GET_SEMAPHORE_SURFACE_LAYOUT_PARAMS lay;
    memset(&lay, 0, sizeof lay);
    if (st == NV_OK) {
        st = rm_control(r.ctl, r.client, H_SUBDEV, NV2080_CTRL_CMD_FB_GET_SEMAPHORE_SURFACE_LAYOUT, &lay, sizeof lay);
        step("GET_SEMAPHORE_SURFACE_LAYOUT", st == NV_OK && lay.size && 2 * lay.size <= 4096,
             "status 0x%x, %llu bytes por semáforo, caps 0x%x, max-submitted en +%llu", st, (unsigned long long) lay.size,
             lay.caps, (unsigned long long) lay.maxSubmittedSemaphoreValueOffset);
    }
    if (st == NV_OK) {
        NV_MEMORY_ALLOCATION_PARAMS m;
        memset(&m, 0, sizeof m);
        m.owner = 0x4e474100u, m.size = 4096;
        m.attr = DRF_DEF(OS32, _ATTR, _LOCATION, _PCI) | DRF_DEF(OS32, _ATTR, _PHYSICALITY, _NONCONTIGUOUS) |
                 DRF_DEF(OS32, _ATTR, _FORMAT, _PITCH) | DRF_DEF(OS32, _ATTR, _COHERENCY, _WRITE_BACK);
        m.attr2 = DRF_DEF(OS32, _ATTR2, _GPU_CACHEABLE, _NO);
        st = rm_alloc(r.ctl, r.client, r.dev, &hmem, NV01_MEMORY_SYSTEM, &m, sizeof m);
        step("memoria de sistema del semáforo (4 KiB, cacheada)", st == NV_OK, "status 0x%x", st);
    }
    if (st == NV_OK) {
        NV_SEMAPHORE_SURFACE_ALLOC_PARAMETERS a;
        memset(&a, 0, sizeof a);
        a.hSemaphoreMem = H_SEMMEM;
        /* 32-bit semaphores keep the max submitted value beside them, in the same cached page */
        a.hMaxSubmittedMem = (lay.caps & NV2080_CTRL_FB_GET_SEMAPHORE_SURFACE_LAYOUT_CAPS_64BIT_SEMAPHORES_SUPPORTED) ?
                             NV01_NULL_OBJECT : H_SEMMEM;
        st = rm_alloc(r.ctl, r.client, H_SUBDEV, &hsem, NV_SEMAPHORE_SURFACE, &a, sizeof a);
        step("NV_SEMAPHORE_SURFACE", st == NV_OK, "status 0x%x", st);
    }
    if (st == NV_OK) {
        st = sem_set(&r, 0, 0);
        uint32_t st1 = sem_set(&r, 1, 0);
        step("SET_VALUE inicial (0 en los índices 0 y 1)", st == NV_OK && st1 == NV_OK, "status 0x%x / 0x%x", st, st1);
        st |= st1;
    }

    IOSurfaceRef s = make_surface(256, 256);
    io_connect_t nv = open_service("NVGAccelerator", NVGA_UC_CONTROL);
    step("IOSurface 256x256 y cliente NVGA", s && nv, "%s", "");
    uint32_t id = s ? IOSurfaceGetID(s) : 0;
    struct nvga_surf_share g;
    memset(&g, 0, sizeof g);
    uint32_t kr = 1;
    if (s && nv && st == NV_OK) {
        caps(nv);
        g.version = NVGA_SURF_SHARE_VERSION, g.surface = id, g.client = r.client, g.size = IOSurfaceGetAllocSize(s);
        kr = surf_call(nv, NVGA_SEL_SURF_GRANT, &g, sizeof g);
        step("SURF_GRANT", !kr && g.status == NVGA_ST_OK, "kr 0x%x, status 0x%x", kr, g.status);
    }
    if (!kr && g.status == NVGA_ST_OK) {
        struct nvga_surf_state ps;
        /* 2: armed with this process's RM handles */
        struct nvga_hold_req h = { .op = NVGA_HOLD_OPEN, .surface = id };
        uint32_t hs = hold_call(nv, &h);
        int ok = plane_state(nv, id, &ps);
        step("HOLD OPEN", hs == NVGA_ST_OK && h.hold && ok && ps.holds_open == 1 && !ps.ready,
             "status 0x%x, hold %u, abiertos %u, ready %u", hs, h.hold, ps.holds_open, ps.ready);
        struct nvga_hold_req a = { .op = NVGA_HOLD_ARM, .surface = id, .hold = h.hold, .sem_client = r.client,
                                   .sem_object = H_SEMSURF, .sem_index = 0, .value = 5 };
        hs = hold_call(nv, &a);
        step("HOLD ARM (handles del proceso, índice 0, valor 5)", hs == NVGA_ST_OK, "status 0x%x", hs);
        st = sem_set(&r, 0, 4);
        ok = plane_state(nv, id, &ps);
        step("SET_VALUE 4: sigue armado, no ready", st == NV_OK && ok && ps.holds_armed == 1 && !ps.ready,
             "status 0x%x, armados %u, ready %u", st, ps.holds_armed, ps.ready);
        st = sem_set(&r, 0, 5);
        ok = plane_state(nv, id, &ps);
        step("SET_VALUE 5: ready, hold retirado", st == NV_OK && ok && ps.ready && !ps.holds_armed && !ps.holds_open,
             "status 0x%x, armados %u, ready %u", st, ps.holds_armed, ps.ready);

        /* 3: armed from the semaphore surface exported to an RMT connection (NVGA_HOLD_ARM_FD) */
        io_connect_t ex = 0;
        uint32_t xs = 0;
        int32_t fd = export_to_conn(&r, H_SUBDEV, H_SEMSURF, &ex, &xs);
        step("EXPORT_OBJECT_TO_FD del semaphore surface", fd >= 0, "status 0x%x, conexión %d", xs, fd);
        h = (struct nvga_hold_req){ .op = NVGA_HOLD_OPEN, .surface = id };
        hs = hold_call(nv, &h);
        a = (struct nvga_hold_req){ .op = NVGA_HOLD_ARM_FD, .surface = id, .hold = h.hold, .sem_client = (uint32_t) fd,
                                    .sem_index = 1, .value = 7 };
        uint32_t as = fd >= 0 && hs == NVGA_ST_OK ? hold_call(nv, &a) : 1;
        ok = plane_state(nv, id, &ps);
        step("HOLD ARM_FD (índice 1, valor 7)", as == NVGA_ST_OK && ok && ps.holds_armed == 1 && !ps.ready,
             "open 0x%x, arm 0x%x, armados %u, ready %u", hs, as, ps.holds_armed, ps.ready);
        st = sem_set(&r, 1, 7);
        ok = plane_state(nv, id, &ps);
        step("SET_VALUE 7: ready, hold retirado", st == NV_OK && ok && ps.ready && !ps.holds_armed,
             "status 0x%x, armados %u, ready %u", st, ps.holds_armed, ps.ready);
        if (ex)
            IOServiceClose(ex);

        /* 4: a connection holding something that is not a semaphore surface; then CANCEL */
        fd = export_to_conn(&r, r.dev, H_SEMMEM, &ex, &xs);
        step("EXPORT_OBJECT_TO_FD de la memoria", fd >= 0, "status 0x%x, conexión %d", xs, fd);
        h = (struct nvga_hold_req){ .op = NVGA_HOLD_OPEN, .surface = id };
        hs = hold_call(nv, &h);
        a = (struct nvga_hold_req){ .op = NVGA_HOLD_ARM_FD, .surface = id, .hold = h.hold, .sem_client = (uint32_t) fd,
                                    .sem_index = 0, .value = 1 };
        as = fd >= 0 && hs == NVGA_ST_OK ? hold_call(nv, &a) : NVGA_ST_OK;
        ok = plane_state(nv, id, &ps);
        step("ARM_FD de algo que no es un semáforo: rechazado", as != NVGA_ST_OK && ok && ps.holds_open == 1 &&
             !ps.holds_armed, "arm 0x%x (UNSUPPORTED 0x%x o RM 0x%x), abiertos %u", as, NVGA_ST_UNSUPPORTED, NVGA_ST_RM,
             ps.holds_open);
        a = (struct nvga_hold_req){ .op = NVGA_HOLD_CANCEL, .surface = id, .hold = h.hold };
        hs = hold_call(nv, &a);
        ok = plane_state(nv, id, &ps);
        step("HOLD CANCEL: ready", hs == NVGA_ST_OK && ok && ps.ready && !ps.holds_open, "status 0x%x, ready %u", hs,
             ps.ready);
        if (ex)
            IOServiceClose(ex);
    }
    if (nv)
        IOServiceClose(nv);
    if (s)
        CFRelease(s);
    rm_proc_close(&r);   /* frees the semaphore surface, its memory and the subdevice with the client */
    printf("%s: %d pasos fallidos\n", failed ? "FAIL" : "PASS", failed);
    return failed ? 1 : 0;
}

static int surf(void)
{
    struct rm_proc r;
    if (!rm_proc_open(&r)) {
        rm_proc_close(&r);
        printf("FAIL: sin cliente RM del proceso\n");
        return 1;
    }
    surf_one(&r, 1920, 1080);
    surf_one(&r, 3840, 2160);
    rm_proc_close(&r);
    printf("%s: %d pasos fallidos\n", failed ? "FAIL" : "PASS", failed);
    return failed ? 1 : 0;
}

#include "nvga_ctl_cpulock.c"   /* A4 2b: nvga_ctl cpulock */
#include "nvga_ctl_flip.c"      /* A5: nvga_ctl flip */

int nvga_ctl_ce(int argc, char **argv);   /* nvga_ctl_ce.c (A4, copy engine) */
int nvga_ctl_all(int argc, char **argv);  /* nvga_ctl_all.c (P9: every stage, with verdicts) */
int main(int argc, char **argv)
{
    /* line by line also into a pipe: `nvga_ctl all` reads each stage's output as it comes (its idle timeout) */
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc > 1 && !strcmp(argv[1], "all"))
        return nvga_ctl_all(argc, argv);
    if (argc > 1 && !strcmp(argv[1], "ce"))
        return nvga_ctl_ce(argc, argv);
    if (argc > 2 && !strcmp(argv[1], "metal"))
        return metal(argv[2]);
    if (argc > 2 && !strcmp(argv[1], "plane-pick"))
        return plane_pick(argv[2]);
    if (argc > 1 && !strcmp(argv[1], "surf"))
        return surf();
    if (argc > 1 && !strcmp(argv[1], "hold"))
        return hold();
    if (argc > 1 && !strcmp(argv[1], "publish")) { extern int nvga_ctl_publish(int, char **); return nvga_ctl_publish(argc - 2, argv + 2); }   /* A6 */
    if (argc > 1 && !strcmp(argv[1], "cpulock"))
        return cpulock();
    if (argc > 1 && !strcmp(argv[1], "present"))
        return present_cmd(argc - 2, argv + 2);
    if (argc > 1 && !strcmp(argv[1], "flip"))
        return flip(argc - 2, argv + 2);   /* A5 */
    if (argc < 2 || (strcmp(argv[1], "caps") && strcmp(argv[1], "selftest"))) {
        fprintf(stderr, "usage: nvga_ctl all [--only ..] [--skip ..] [--ce MiB,..] [--frames N] [--idle S] [--max S] [--log DIR] | caps | selftest [MiB] | ce [MiB] | metal on|off | surf | hold | cpulock | flip [frames] [BGRA|RGhA|rgb10a2:XXXX] | present on|off | plane-pick 0|1 | publish [nvgmetal|applegl|nvgl]\n");
        return 2;
    }
    io_connect_t ctl = open_service(NVGA_CTL_SERVICE, NVGA_UC_CONTROL);
    if (!ctl) {
        printf("FAIL  NVGAControl no está (¿arranque K1 con nvga=1?, ¿root?)\n");
        return 1;
    }
    if (!caps(ctl) || !strcmp(argv[1], "caps"))
        return failed ? 1 : 0;

    uint32_t mib = argc > 2 ? (uint32_t) strtoul(argv[2], NULL, 0) : 40;
    struct nvga_selftest t;
    size_t n = sizeof t;

    /* a first SELFTEST without a client: reports NVGA's RM state and the GPU before this process opens anything */
    memset(&t, 0, sizeof t);
    t.version = NVGA_SELFTEST_VERSION, t.mib = 1;
    kern_return_t kr = IOConnectCallStructMethod(ctl, NVGA_SEL_SELFTEST, &t, sizeof t, &t, &n);
    step("RM de NVGA abierto", kr == KERN_SUCCESS && t.open_status == 0, "status 0x%x, gpu 0x%x",
         t.open_status, t.gpu_id);
    if (kr != KERN_SUCCESS || t.open_status)
        return 1;
    printf("      cliente NVGA 0x%x, device instance %u\n", t.h_client, t.device_instance);
    uint32_t gpu_id = t.gpu_id, inst = t.device_instance;

    io_connect_t gc = open_service("XnuNvgRM", RMT_KIND_DEVICE);   /* kept open until the end */
    step("conexión RMT de la GPU", gc != 0, "%s", "");
    if (!gc)
        return 1;
    io_connect_t rc = open_service("XnuNvgRM", RMT_KIND_CONTROL);
    step("conexión RMT de control", rc != 0, "%s", "");
    if (!rc)
        return 1;
    NvU32 ids[1] = { gpu_id };
    uint64_t e = rmt(rc, NV_ESC_ATTACH_GPUS_TO_FD, ids, sizeof ids);
    step("ATTACH_GPUS_TO_FD", e == 0, "errno %llu, gpu 0x%x", (unsigned long long) e, gpu_id);
    NvHandle client = 0;
    uint32_t st = rm_alloc(rc, 0, 0, &client, NV01_ROOT_CLIENT, &client, sizeof client);
    step("cliente RM del proceso", st == NV_OK && client, "status 0x%x, cliente 0x%x", st, client);
    if (st != NV_OK || !client)
        return 1;
    NV0080_ALLOC_PARAMETERS dev;
    memset(&dev, 0, sizeof dev);
    dev.deviceId = inst, dev.hClientShare = client;
    NvHandle hdev = H_DEVICE;
    st = rm_alloc(rc, client, client, &hdev, NV01_DEVICE_0, &dev, sizeof dev);
    step("device del proceso", st == NV_OK, "status 0x%x, instance %u", st, inst);

    memset(&t, 0, sizeof t);
    t.version = NVGA_SELFTEST_VERSION, t.mib = mib, t.client = client;
    n = sizeof t;
    kr = IOConnectCallStructMethod(ctl, NVGA_SEL_SELFTEST, &t, sizeof t, &t, &n);
    step("SELFTEST llamado", kr == KERN_SUCCESS, "kr 0x%x", kr);
    step("VRAM de NVGA (LOCAL_USER pitch)", t.alloc_status == 0, "status 0x%x, %llu bytes", t.alloc_status,
         (unsigned long long) t.granted_bytes);
    step("page-on por BAR1", t.pageon_status == 0, "status 0x%x, %llu ns", t.pageon_status, (unsigned long long) t.pageon_ns);
    step("page-off por BAR1", t.pageoff_status == 0, "status 0x%x, %llu ns", t.pageoff_status, (unsigned long long) t.pageoff_ns);
    step("contenido idéntico", t.compare_ok == 1, "primer error en 0x%llx", (unsigned long long) t.first_mismatch);
    printf("      %u MiB: page-on %.0f MiB/s, page-off %.0f MiB/s, alloc %llu us\n", mib, mbps(mib, t.pageon_ns),
           mbps(mib, t.pageoff_ns), (unsigned long long) (t.alloc_ns / 1000));
    step("grant al cliente del proceso", t.grant_status == NVGA_ST_OK, "status 0x%x, memoria 0x%x",
         t.grant_status, t.source_memory);
    step("grant a un cliente ajeno rechazado", t.refuse_status == NVGA_ST_NOT_OWNER, "status 0x%x",
         t.refuse_status);
    if (t.grant_status == NVGA_ST_OK) {
        st = rm_dup(rc, client, hdev, H_DUP, t.source_client, t.source_memory);
        step("DUP de la memoria de NVGA", st == NV_OK, "status 0x%x, %u MiB", st, mib);
        if (st == NV_OK)
            step("free del DUP", rm_free(rc, client, hdev, H_DUP) == NV_OK, "%s", "");
    }
    kr = IOConnectCallStructMethod(ctl, NVGA_SEL_SELFTEST_END, NULL, 0, NULL, NULL);
    step("SELFTEST_END (revoke y free)", kr == KERN_SUCCESS, "kr 0x%x", kr);
    if (t.grant_status == NVGA_ST_OK) {
        st = rm_dup(rc, client, hdev, H_DUP, t.source_client, t.source_memory);
        step("DUP tras el revoke rechazado", st != NV_OK, "status 0x%x", st);
        if (st == NV_OK)
            rm_free(rc, client, hdev, H_DUP);
    }
    rm_free(rc, client, client, client);
    IOServiceClose(rc);
    IOServiceClose(gc);
    IOServiceClose(ctl);
    printf("%s: %d pasos fallidos\n", failed ? "FAIL" : "PASS", failed);
    return failed ? 1 : 0;
}
