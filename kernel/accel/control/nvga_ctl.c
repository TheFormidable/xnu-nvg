/* SPDX-License-Identifier: Apache-2.0
 *
 * nvga_ctl: the A3a check of NVGAControl on the card (K1 boot with nvga=1). macOS user tool, run as root.
 *
 *   nvga_ctl caps
 *   nvga_ctl selftest [MiB]      default 40 (two full 16 MiB BAR1 windows and a partial one)
 *   nvga_ctl metal on|off        A3m: publish (or withdraw) MetalPluginName on NVGAccelerator, after login
 *                                (docs/NVGA-A3m-metal.md); only processes started afterwards see the Metal device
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
 * Exit status 0 only when every step passed.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include "nvtypes.h"
#include "nvstatus.h"
#include "nvos.h"
#include "class/cl0000.h"
#include "class/cl0080.h"
#include "nv_escape.h"
#include "nv-ioctl-numbers.h"
#include "nvga_abi.h"
#include "nvga_selftest.h"

#define RMT_KIND_CONTROL 0u   /* XnuNvgRMT types (kernel/xnu/kpi/nvxnu_userclient.cpp) */
#define RMT_KIND_DEVICE  1u
#define RMT_SEL_RM 1u
#define H_DEVICE 0x4e474301u  /* this tool's handles */
#define H_DUP    0x4e474302u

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

int main(int argc, char **argv)
{
    if (argc > 2 && !strcmp(argv[1], "metal"))
        return metal(argv[2]);
    if (argc < 2 || (strcmp(argv[1], "caps") && strcmp(argv[1], "selftest"))) {
        fprintf(stderr, "usage: nvga_ctl caps | selftest [MiB] | metal on|off\n");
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
