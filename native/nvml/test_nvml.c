/* Stage 149: NVML module tests. Part 1 drives the front end with a fixture backend; part 2 runs the RM backend against
 * a fake guest RM ABI that checks the exact request order and arguments libcuda uses, and answers like RM did on the
 * RTX 5050 (GB207: architecture 0x1b0, implementation 7). No GPU, no vfd. */
#include "nvg_nvml.h"
#ifndef NVG_NVML_DRIVER_VERSION
#define NVG_NVML_DRIVER_VERSION "620.85.02"
#endif
#include "../rm_card.h"
#include "../rm_hierarchy.h"
#include "../rm_register.h"
#include "../rm_root.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

int nvg_nvml_InitWithFlags(unsigned), nvg_nvml_Init(void), nvg_nvml_Init_v2(void), nvg_nvml_Shutdown(void);
int nvg_nvml_DeviceGetCount_v2(unsigned *), nvg_nvml_DeviceGetCount(unsigned *);
int nvg_nvml_DeviceGetHandleByIndex_v2(unsigned, void **), nvg_nvml_DeviceGetHandleByIndex(unsigned, void **);
int nvg_nvml_DeviceGetArchitecture(void *, unsigned *), nvg_nvml_DeviceGetUUID(void *, char *, unsigned);
int nvg_nvml_InternalGetExportTable(const void **, const void *);
const char *nvg_nvml_ErrorString(int);

/* ---------- part 1: fixture backend ---------- */
static int fx_rc, fx_uuid_status, fx_enumerates, fx_releases; static uint32_t fx_arch = 0x1b0, fx_impl = 7;
static int fx_enum(void *ctx, struct nvg_nvml_device_facts *out, unsigned cap, unsigned *n) {
    (void)ctx; assert(cap >= 1); fx_enumerates++;
    if (fx_rc) return fx_rc;
    memset(out, 0, sizeof *out); out->size = sizeof *out; out->gpu_id = 0x100;
    out->rm_arch = fx_arch; out->rm_impl = fx_impl; out->uuid_status = fx_uuid_status;
    if (!fx_uuid_status) strcpy(out->uuid, "GPU-12345678-1234-1234-1234-123456789abc");
    *n = 1; return 0;
}
static void fx_release(void *ctx) { (void)ctx; fx_releases++; }
#ifndef NVG_NVML_UNVERIFIED_TABLES
typedef int (*chip_fn)(void *, unsigned *);
#endif
static void part1(void) {
    unsigned n = 9, a = 0; void *d = NULL; char u[96];
#ifndef NVG_NVML_UNVERIFIED_TABLES
    unsigned chip = 0;
#endif
    assert(nvg_nvml_DeviceGetCount_v2(&n) == NVG_NVML_ERROR_UNINITIALIZED && n == 9);
    assert(nvg_nvml_Shutdown() == NVG_NVML_ERROR_UNINITIALIZED);
    assert(nvg_nvml_InitWithFlags(0) == NVG_NVML_ERROR_DRIVER_NOT_LOADED);   /* no backend yet */
    struct nvg_nvml_backend b = { NVG_NVML_BACKEND_ABI, "fixture", NULL, fx_enum, fx_release };
    assert(!nvg_nvml_set_backend(&b));
    fx_rc = NVG_NVML_ERROR_UNKNOWN;
    assert(nvg_nvml_InitWithFlags(0) == NVG_NVML_ERROR_UNKNOWN && fx_releases == 1);
    fx_rc = 0;
    assert(nvg_nvml_InitWithFlags(1) == NVG_NVML_ERROR_NOT_SUPPORTED && fx_enumerates == 1);
    assert(!nvg_nvml_InitWithFlags(0) && fx_enumerates == 2);
    assert(nvg_nvml_set_backend(&b) == 16);
    assert(!nvg_nvml_Init() && !nvg_nvml_Init_v2() && fx_enumerates == 2);   /* reference count, no second read */
    assert(!nvg_nvml_DeviceGetCount_v2(&n) && n == 1 && !nvg_nvml_DeviceGetCount(&n) && n == 1);
    assert(nvg_nvml_DeviceGetCount_v2(NULL) == NVG_NVML_ERROR_INVALID_ARGUMENT);
    assert(nvg_nvml_DeviceGetHandleByIndex_v2(1, &d) == NVG_NVML_ERROR_INVALID_ARGUMENT);
    assert(!nvg_nvml_DeviceGetHandleByIndex_v2(0, &d) && d);
    void *d1 = NULL; assert(!nvg_nvml_DeviceGetHandleByIndex(0, &d1) && d1 == d);
#ifdef NVG_NVML_UNVERIFIED_TABLES
    assert(nvg_nvml_DeviceGetArchitecture(d, &a) == NVG_NVML_ERROR_NOT_SUPPORTED);
#else
    assert(!nvg_nvml_DeviceGetArchitecture(d, &a) && a == 10);   /* NVML_DEVICE_ARCH_BLACKWELL */
#endif
    assert(nvg_nvml_DeviceGetArchitecture((char *)d + 1, &a) == NVG_NVML_ERROR_INVALID_ARGUMENT);
    assert(nvg_nvml_DeviceGetArchitecture(d, NULL) == NVG_NVML_ERROR_INVALID_ARGUMENT);
    assert(nvg_nvml_DeviceGetUUID(d, u, 10) == NVG_NVML_ERROR_INSUFFICIENT_SIZE);
    assert(!nvg_nvml_DeviceGetUUID(d, u, sizeof u) && !strcmp(u, "GPU-12345678-1234-1234-1234-123456789abc"));
    static const unsigned char id[16] = {0xc4,0xfe,0x3e,0x6c,0xc9,0x8f,0x6c,0x4e,0xa3,0x27,0xee,0x69,0x6e,0x12,0xf7,0xc4};
    static const unsigned char other[16] = {0xb8,0x1d,0xd7,0x30};
    const void *t = NULL;
    assert(nvg_nvml_InternalGetExportTable(&t, other) == NVG_NVML_ERROR_INVALID_ARGUMENT && !t);
    assert(nvg_nvml_InternalGetExportTable(NULL, id) == NVG_NVML_ERROR_INVALID_ARGUMENT);
#ifdef NVG_NVML_UNVERIFIED_TABLES
    assert(nvg_nvml_InternalGetExportTable(&t, id) == NVG_NVML_ERROR_NOT_SUPPORTED && !t);
    char js[2048]; nvg_nvml_describe(js, sizeof js); printf("%s\n", js);
    assert(strstr(js, "\"chip\":\"0xffffffff\""));
#else
    assert(!nvg_nvml_InternalGetExportTable(&t, id) && t);
    const void *const *slots = t;
    assert((uintptr_t)slots[0] == 0x9b8 && !slots[1] && !slots[2] && slots[3] && !slots[0x810 / 8]);
    chip_fn chipf = (chip_fn)(uintptr_t)slots[0x808 / 8];
    assert(!chipf(d, &chip) && chip == 0x5a);
    assert(chipf(NULL, &chip) == NVG_NVML_ERROR_INVALID_ARGUMENT);
    int (*other_slot)(void) = (int (*)(void))(uintptr_t)slots[3];
    assert(other_slot() == NVG_NVML_ERROR_NOT_SUPPORTED && other_slot() == NVG_NVML_ERROR_NOT_SUPPORTED);
    char js[2048]; nvg_nvml_describe(js, sizeof js); printf("%s\n", js);
    assert(strstr(js, "\"chip\":\"0x5a\"") && strstr(js, "\"etbl_unsupported\":[\"0x18\"]"));
#endif
    assert(!nvg_nvml_Shutdown() && !nvg_nvml_Shutdown() && fx_releases == 1);
    assert(!nvg_nvml_Shutdown() && fx_releases == 2);
    assert(nvg_nvml_DeviceGetArchitecture(d, &a) == NVG_NVML_ERROR_UNINITIALIZED);
    /* unknown pairs keep NVIDIA's answers: chip 0xFFFFFFFF, architecture 0xFFFFFFFF, both with success */
    fx_arch = 0x1b0; fx_impl = 0x1;
    assert(!nvg_nvml_InitWithFlags(0) && !nvg_nvml_DeviceGetHandleByIndex_v2(0, &d));
    #ifndef NVG_NVML_UNVERIFIED_TABLES
    assert(!chipf(d, &chip) && chip == 0xffffffffu);
#endif
    assert(!nvg_nvml_Shutdown());
    fx_arch = 0x1d0; fx_impl = 0; fx_uuid_status = NVG_NVML_ERROR_UNKNOWN;
    assert(!nvg_nvml_InitWithFlags(0) && !nvg_nvml_DeviceGetHandleByIndex_v2(0, &d));
    #ifdef NVG_NVML_UNVERIFIED_TABLES
    assert(nvg_nvml_DeviceGetArchitecture(d, &a) == NVG_NVML_ERROR_NOT_SUPPORTED);
#else
    assert(!nvg_nvml_DeviceGetArchitecture(d, &a) && a == 0xffffffffu);
#endif
    assert(nvg_nvml_DeviceGetUUID(d, u, sizeof u) == NVG_NVML_ERROR_UNKNOWN);   /* the RM error, not a made-up UUID */
    assert(!nvg_nvml_Shutdown());
    fx_arch = 0x190; assert(!nvg_nvml_InitWithFlags(0) && !nvg_nvml_DeviceGetHandleByIndex_v2(0, &d));
    #ifdef NVG_NVML_UNVERIFIED_TABLES
    assert(nvg_nvml_DeviceGetArchitecture(d, &a) == NVG_NVML_ERROR_NOT_SUPPORTED);
#else
    assert(!nvg_nvml_DeviceGetArchitecture(d, &a) && a == 8);       /* Ada */
#endif
    assert(!nvg_nvml_Shutdown());
    assert(!strcmp(nvg_nvml_ErrorString(3), "Not Supported") && !strcmp(nvg_nvml_ErrorString(12345), "Unknown Error"));
}

/* ---------- part 2: RM backend against a fake guest RM ABI ---------- */
static int step, fds_open, errno_v;
static int *fake_errno(void) { return &errno_v; }
static int fake_open(const char *p, int flags, unsigned mode) {
    assert(flags == 0x80002 && !mode);
    if (!strcmp(p, "/dev/nvidiactl")) { fds_open++; return 20 + step; }
    assert(!strcmp(p, "/dev/nvidia0")); fds_open++; return 50;
}
static int fake_close(int fd) { (void)fd; fds_open--; return 0; }
static int fail_at = -1;
static int fake_ioctl(int fd, unsigned long req, ...) {
    va_list ap; va_start(ap, req); void *arg = va_arg(ap, void *); va_end(ap);
    int s = step++;
    if (s == fail_at) { errno_v = 22; return -1; }
    if (req == NVG_CARD_REQUEST(32)) {
        struct nvg_rm_card *c = arg; assert(fd >= 20 && fd < 50);
        c[0].valid = 1; c[0].pci.vendor_id = 0x10de; c[0].pci.device_id = 0x2d83; c[0].pci.bus = 1; c[0].gpu_id = 0x100; c[0].minor_number = 0;
        return 0;
    }
    if (req == NVG_IOCTL_RM_ALLOC64) {
        struct nvg_rm_alloc64 *a = arg;
        if (a->cls == NVG_ROOT_CLIENT) { assert(!a->root && !a->parent && !a->object && !a->params); a->object = 0xc1d00001; return 0; }
        if (a->cls == NVG_RM_DEVICE) {
            struct nvg_device_params *d = (void *)(uintptr_t)a->params;
            assert(a->root == 0xc1d00001 && a->parent == 0xc1d00001 && a->object == 0x6e760001 && !a->size);
            assert(d->device == 0 && d->share == 0xc1d00001 && d->va_mode == NVG_DEVICE_VAMODE_MULTIPLE && !d->flags && !d->va_size);
            return 0;
        }
        assert(a->cls == NVG_RM_SUBDEVICE && a->parent == 0x6e760001 && a->object == 0x6e760002);
        assert(((struct nvg_subdevice_params *)(uintptr_t)a->params)->subdevice == 0);
        return 0;
    }
    if (req == NVG_IOCTL_REGISTER_FD) { assert(fd == 50 && ((struct nvg_rm_register *)arg)->ctl_fd >= 20); return 0; }
    if (req == NVG_IOCTL_RM_FREE) { struct nvg_rm_free *f = arg; assert(f->root == 0xc1d00001); return 0; }
    assert(req == NVG_IOCTL_RM_CONTROL);
    struct nvg_rm_control *q = arg;
    switch (q->cmd) {
    case NVG_GPU_PROBED_IDS: { struct nvg_gpu_probed_ids *p = (void *)(uintptr_t)q->params; assert(q->size == 384);
        for (unsigned k = 0; k < 32; k++) { p->ids[k] = p->excluded[k] = NVG_GPU_INVALID_ID; }
        p->ids[0] = 0x100; return 0; }
    case NVG_GPU_ATTACH_IDS: { struct nvg_gpu_attach_ids *p = (void *)(uintptr_t)q->params;
        assert(q->size == 132 && p->ids[0] == 0x100 && p->ids[1] == NVG_GPU_INVALID_ID && p->ids[31] == NVG_GPU_INVALID_ID); return 0; }
    case NVG_GPU_ID_INFO: { struct nvg_gpu_info *p = (void *)(uintptr_t)q->params; assert(p->gpu_id == 0x100); p->device = 0; p->subdevice = 0; return 0; }
    case NVG_ARCH_INFO: { struct nvg_arch_info *p = (void *)(uintptr_t)q->params; assert(q->object == 0x6e760002 && q->size == 16);
        p->architecture = 0x1b0; p->implementation = 7; p->revision = 0xa1; return 0; }
    case NVG_GPU_NAME: { struct nvg_gpu_name *p = (void *)(uintptr_t)q->params; assert(q->object == 0x6e760002 && q->size == 68 && !p->flags);
        strcpy(p->name, "NVIDIA GeForce RTX 5050"); return 0; }
    case 0x20801801u: { uint32_t *p = (void *)(uintptr_t)q->params; assert(q->object == 0x6e760002 && q->size == 16);
        p[0] = 0x2d8310de; p[1] = 0x53511462; return 0; }
    case 0x20800131u: { uint32_t *p = (void *)(uintptr_t)q->params; assert(q->object == 0x6e760002 && q->size == 4); *p = 0; return 0; }
    case 0x13eu: { char *p = (void *)(uintptr_t)q->params; assert(q->object == 0xc1d00001 && q->size == 1032); strcpy(p, NVG_NVML_DRIVER_VERSION); return 0; }
    case NVG_FB_INFO_V2: { struct nvg_fb_info *p = (void *)(uintptr_t)q->params; assert(q->object == 0x6e760002 && q->size == 1028 && p->count == 2);
        assert(p->entries[0].index == 8 && p->entries[1].index == 0x16); p->entries[0].data = 8u << 20; p->entries[1].data = 6u << 20; return 0; }
    case NVG_GPU_GID_INFO: { struct nvg_gid_info *p = (void *)(uintptr_t)q->params; assert(q->size == 268 && !p->index && p->flags == NVG_GID_FLAGS_ASCII);
        strcpy((char *)p->data, "GPU-a1b2c3d4-0000-1111-2222-333344445555"); p->length = 41; return 0; }
    }
    assert(0); return -1;
}
static void part2(void) {
    struct nvg_nvml_host host = { NVG_NVML_HOST_ABI, fake_open, fake_ioctl, fake_close, fake_errno };
    const struct nvg_nvml_symbol *syms; unsigned n = 0;
    assert(nvg_nvml_module_v1(&host, &syms, &n) == 0 && n == 23);
    int (*init)(unsigned) = NULL; int (*uuidf)(void *, char *, unsigned) = NULL;
    for (unsigned k = 0; k < n; k++) {
        if (!strcmp(syms[k].name, "nvmlInitWithFlags")) init = (int (*)(unsigned))syms[k].address;
        if (!strcmp(syms[k].name, "nvmlDeviceGetUUID")) uuidf = (int (*)(void *, char *, unsigned))syms[k].address;
    }
    assert(init && uuidf);
    assert(!init(0));
    printf("RM backend steps %d\n", step);
    assert(step == 18 && fds_open == 0);   /* card; card, client, probed, attach, register, id, device, subdevice, name, pci, compute, version, arch, gid, 3 frees */
    void *d; char u[96]; unsigned a;
    assert(!nvg_nvml_DeviceGetHandleByIndex_v2(0, &d));
#ifdef NVG_NVML_UNVERIFIED_TABLES
    assert(nvg_nvml_DeviceGetArchitecture(d, &a) == NVG_NVML_ERROR_NOT_SUPPORTED);
#else
    assert(!nvg_nvml_DeviceGetArchitecture(d, &a) && a == 10);
#endif
    assert(!uuidf(d, u, sizeof u) && !strcmp(u, "GPU-a1b2c3d4-0000-1111-2222-333344445555"));
    {   /* what libnvoptix asks: each answer is the fact RM gave */
        extern int nvg_nvml_DeviceGetName(void *, char *, unsigned), nvg_nvml_SystemGetDriverVersion(char *, unsigned), nvg_nvml_DeviceGetPciInfo(void *, void *);
        extern int nvg_nvml_DeviceGetHandleByPciBusId(const char *, void **), nvg_nvml_DeviceGetHandleByUUID(const char *, void **);
        extern int nvg_nvml_DeviceGetMemoryInfo(void *, void *), nvg_nvml_DeviceGetComputeMode(void *, int *), nvg_nvml_DeviceSetComputeMode(void *, int);
        extern int nvg_nvml_DeviceGetNvLinkState(void *, unsigned, int *);
        char name[64], small[4], ver[80]; void *d2 = NULL; int mode = 9, act = 9;
        struct { char bus[16]; uint32_t domain, busn, dev, id, sub, res[4]; } pci; uint64_t mem[3];
        assert(!nvg_nvml_DeviceGetName(d, name, sizeof name) && !strcmp(name, "NVIDIA GeForce RTX 5050"));
        assert(nvg_nvml_DeviceGetName(d, small, sizeof small) == NVG_NVML_ERROR_INSUFFICIENT_SIZE);
        assert(!nvg_nvml_SystemGetDriverVersion(ver, sizeof ver) && !strcmp(ver, NVG_NVML_DRIVER_VERSION));
        assert(!nvg_nvml_DeviceGetPciInfo(d, &pci) && !strcmp(pci.bus, "0000:01:00.0") && pci.busn == 1 && pci.id == 0x2d8310de && pci.sub == 0x53511462);
        assert(!nvg_nvml_DeviceGetHandleByPciBusId("00000000:01:00.0", &d2) && d2 == d);
        assert(nvg_nvml_DeviceGetHandleByPciBusId("0000:02:00.0", &d2) == NVG_NVML_ERROR_NOT_FOUND);
        d2 = NULL; assert(!nvg_nvml_DeviceGetHandleByUUID(u, &d2) && d2 == d);
        assert(nvg_nvml_DeviceGetHandleByUUID("GPU-none", &d2) == NVG_NVML_ERROR_NOT_FOUND);
        assert(!nvg_nvml_DeviceGetComputeMode(d, &mode) && mode == 0);
        assert(nvg_nvml_DeviceSetComputeMode(d, 3) == NVG_NVML_ERROR_NO_PERMISSION);
        assert(nvg_nvml_DeviceGetNvLinkState(d, 0, &act) == NVG_NVML_ERROR_NOT_SUPPORTED && act == 9);
        step = 0;
        assert(!nvg_nvml_DeviceGetMemoryInfo(d, mem) && mem[0] == 8ull << 30 && mem[1] == 6ull << 30 && mem[2] == 2ull << 30 && fds_open == 0);
        assert(step == 13);   /* card; card, client, probed, attach, register, id, device, subdevice, fb info, 3 frees */
    }
    assert(!nvg_nvml_Shutdown());
    /* any failing step: init fails, everything opened is closed */
    for (int f = 0; f < 18; f++) {
        step = 0; fail_at = f;
        int rc = init(0);
        if (f >= 9) {   /* a fact's control (name, PCI, compute mode, version, arch, GID): the device stays, that fact is an error; a failed free is logged */
            assert(!rc); assert(!nvg_nvml_Shutdown());
        } else assert(rc == NVG_NVML_ERROR_UNKNOWN);
        assert(fds_open == 0);
    }
}
int main(void) { part1(); part2(); puts("NVML_TEST PASS"); return 0; }
