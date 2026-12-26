/* SPDX-License-Identifier: GPL-3.0-only
 *
 * Stage 149: the NVML front end (see nvg_nvml.h). The entry points keep the public nvml.h ABI and the rules of
 * NVIDIA's libnvidia-ml.so.620.70.06 that NGX depends on, as reviewed in cuda-analisis/nvml/nvml-analisis.md:
 *   - nvmlInitWithFlags/nvmlInit_v2/nvmlInit share one reference count; the first one asks the backend for every
 *     GPU's facts (read from RM), the last nvmlShutdown lets the backend go;
 *   - nvmlDeviceGetArchitecture maps RM's NV2080_CTRL_MC_ARCH_INFO architecture in NVIDIA's two steps
 *     (cDeviceGetChipInformation's family switch, then tsapi's 14-entry table);
 *   - the export table 6c3efec4-8fc9-4e6c-a327-ee696e12f7c4 has NVIDIA's size and NULL slots; slot 0x808/8 is
 *     tsapiDeviceGetChipArchitectureID ((architecture, implementation) -> chipId with NVIDIA's 0x4a-entry table);
 *     every other function slot answers NVML_ERROR_NOT_SUPPORTED and is logged once.
 * Architecture and export-table metadata come from the inspected NVML binary of the release (620.70.06 or 620.85.02). Otherwise,
 * NVG_NVML_UNVERIFIED_TABLES disables those version-sensitive answers until its binary is audited; general RM-backed
 * facts remain available. Functions not exported by this module are absent from dlsym. */
#include "nvg_nvml.h"
#include "nvml_tables.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#define EXPORT __attribute__((visibility("default")))
struct device { struct nvg_nvml_device_facts f; };
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static unsigned init_count, ndev;
static struct device devs[NVG_NVML_DEVICE_MAX];
static struct nvg_nvml_backend backend;
static int last_enumerate = -1;
static atomic_uint calls[8];   /* init, shutdown, count, handle, arch, chip, uuid, etbl */

static void note(const char *what, int rc) {
    fprintf(stderr, "NVG_NVML %s rc=%d devices=%u init_count=%u backend=%s\n", what, rc, ndev, init_count, backend.name ? backend.name : "none");
}

/* ---------- NVIDIA's tables ---------- */
static uint32_t family_of(uint32_t arch) {
    for (unsigned k = 0; k < NVG_NVML_FAMILIES; k++) if (nvg_nvml_families[k].arch == arch) return nvg_nvml_families[k].family;
    return UINT32_MAX;
}
static uint32_t nvml_arch_of(uint32_t rm_arch) {
#ifdef NVG_NVML_UNVERIFIED_TABLES
    (void)family_of(rm_arch);
    (void)nvg_nvml_arch_by_family;
    return UINT32_MAX;
#else
    uint32_t i = family_of(rm_arch) - 5u;   /* unsigned wrap for an unknown family, as in tsapi (subl $5; cmpl $0xd; jbe) */
    return i <= 13u ? nvg_nvml_arch_by_family[i] : UINT32_MAX;
#endif
}
static uint32_t chip_of(uint32_t arch, uint32_t impl) {
#ifdef NVG_NVML_UNVERIFIED_TABLES
    (void)arch; (void)impl;
    (void)nvg_nvml_chips;
    return UINT32_MAX;
#else
    for (unsigned k = 0; k < NVG_NVML_CHIPS; k++) if (nvg_nvml_chips[k].arch == arch && nvg_nvml_chips[k].impl == impl) return nvg_nvml_chips[k].chip;
    return UINT32_MAX;
#endif
}

/* ---------- init / shutdown ---------- */
int nvg_nvml_set_backend(const struct nvg_nvml_backend *b) {
    if (!b || b->abi != NVG_NVML_BACKEND_ABI || !b->enumerate) return 22;
    pthread_mutex_lock(&lock);
    int rc = init_count ? 16 : 0;
    if (!rc) backend = *b;
    pthread_mutex_unlock(&lock);
    return rc;
}
static int init_locked(void) {
    if (init_count) { init_count++; return NVG_NVML_SUCCESS; }
    if (!backend.enumerate) return NVG_NVML_ERROR_DRIVER_NOT_LOADED;
    struct nvg_nvml_device_facts f[NVG_NVML_DEVICE_MAX];
    memset(f, 0, sizeof f);
    unsigned n = 0;
    int rc = backend.enumerate(backend.ctx, f, NVG_NVML_DEVICE_MAX, &n);
    last_enumerate = rc;
    if (rc == NVG_NVML_SUCCESS && n > NVG_NVML_DEVICE_MAX) rc = NVG_NVML_ERROR_UNKNOWN;
    for (unsigned k = 0; rc == NVG_NVML_SUCCESS && k < n; k++) {
        if (f[k].size < sizeof(struct nvg_nvml_device_facts)) rc = NVG_NVML_ERROR_UNKNOWN;
        else if ((!f[k].name_status && !memchr(f[k].name, 0, sizeof f[k].name)) || (!f[k].driver_status && !memchr(f[k].driver, 0, sizeof f[k].driver))) rc = NVG_NVML_ERROR_UNKNOWN;
        else if (!f[k].uuid_status && !memchr(f[k].uuid, 0, sizeof f[k].uuid)) rc = NVG_NVML_ERROR_UNKNOWN;
    }
    if (rc != NVG_NVML_SUCCESS) {
        if (backend.release) backend.release(backend.ctx);
        return rc;
    }
    memset(devs, 0, sizeof devs);
    for (unsigned k = 0; k < n; k++) devs[k].f = f[k];
    ndev = n; init_count = 1;
    return NVG_NVML_SUCCESS;
}
static int init_with_flags(unsigned flags, const char *what) {
    atomic_fetch_add(&calls[0], 1);
    /* NVML_INIT_FLAG_NO_GPUS (1) and NO_ATTACH (2) change what NVML enumerates; not implemented, so refused. */
    if (flags) { fprintf(stderr, "NVG_NVML %s flags=0x%x refused: only flags 0 are implemented\n", what, flags); return NVG_NVML_ERROR_NOT_SUPPORTED; }
    pthread_mutex_lock(&lock);
    int rc = init_locked();
    note(what, rc);
    pthread_mutex_unlock(&lock);
    return rc;
}
EXPORT int nvg_nvml_InitWithFlags(unsigned flags) { return init_with_flags(flags, "nvmlInitWithFlags"); }
EXPORT int nvg_nvml_Init_v2(void) { return init_with_flags(0, "nvmlInit_v2"); }
EXPORT int nvg_nvml_Init(void) { return init_with_flags(0, "nvmlInit"); }
EXPORT int nvg_nvml_Shutdown(void) {
    atomic_fetch_add(&calls[1], 1);
    pthread_mutex_lock(&lock);
    int rc = NVG_NVML_SUCCESS;
    if (!init_count) rc = NVG_NVML_ERROR_UNINITIALIZED;
    else if (!--init_count) {
        if (backend.release) backend.release(backend.ctx);
        memset(devs, 0, sizeof devs); ndev = 0;
    }
    note("nvmlShutdown", rc);
    pthread_mutex_unlock(&lock);
    return rc;
}

/* ---------- devices ---------- */
EXPORT int nvg_nvml_DeviceGetCount_v2(unsigned *count) {
    atomic_fetch_add(&calls[2], 1);
    pthread_mutex_lock(&lock);
    int rc = !init_count ? NVG_NVML_ERROR_UNINITIALIZED : !count ? NVG_NVML_ERROR_INVALID_ARGUMENT : NVG_NVML_SUCCESS;
    if (!rc) *count = ndev;
    pthread_mutex_unlock(&lock);
    return rc;
}
EXPORT int nvg_nvml_DeviceGetHandleByIndex_v2(unsigned index, void **device) {
    atomic_fetch_add(&calls[3], 1);
    pthread_mutex_lock(&lock);
    int rc = !init_count ? NVG_NVML_ERROR_UNINITIALIZED : (!device || index >= ndev) ? NVG_NVML_ERROR_INVALID_ARGUMENT : NVG_NVML_SUCCESS;
    if (!rc) *device = &devs[index];
    pthread_mutex_unlock(&lock);
    return rc;
}
/* v1 differs from v2 only for GPUs the process may not touch; the backend lists only GPUs it opened. */
EXPORT int nvg_nvml_DeviceGetCount(unsigned *count) { return nvg_nvml_DeviceGetCount_v2(count); }
EXPORT int nvg_nvml_DeviceGetHandleByIndex(unsigned index, void **device) { return nvg_nvml_DeviceGetHandleByIndex_v2(index, device); }
/* Under the lock: the device a handle names, or NULL. */
static struct device *device_of(const void *h) {
    for (unsigned k = 0; k < ndev; k++) if (h == &devs[k]) return &devs[k];
    return NULL;
}
static int device_call(const void *h, const void *out, struct device **d) {
    if (!init_count) return NVG_NVML_ERROR_UNINITIALIZED;
    if (!(*d = device_of(h)) || !out) return NVG_NVML_ERROR_INVALID_ARGUMENT;
    return NVG_NVML_SUCCESS;
}
EXPORT int nvg_nvml_DeviceGetArchitecture(void *h, unsigned *arch) {
    atomic_fetch_add(&calls[4], 1);
    pthread_mutex_lock(&lock);
    struct device *d; int rc = device_call(h, arch, &d);
    if (!rc) rc = d->f.arch_status;
#ifdef NVG_NVML_UNVERIFIED_TABLES
    if (!rc) rc = NVG_NVML_ERROR_NOT_SUPPORTED;
#else
    if (!rc) *arch = nvml_arch_of(d->f.rm_arch);
#endif
    pthread_mutex_unlock(&lock);
    return rc;
}
/* Export-table slot 0x808: tsapiDeviceGetChipArchitectureID(nvmlDevice_t, unsigned *chipId). */
static int chip_architecture_id(void *h, unsigned *chip) {
    atomic_fetch_add(&calls[5], 1);
    pthread_mutex_lock(&lock);
    struct device *d; int rc = device_call(h, chip, &d);
    if (!rc) rc = d->f.arch_status;
#ifdef NVG_NVML_UNVERIFIED_TABLES
    if (!rc) rc = NVG_NVML_ERROR_NOT_SUPPORTED;
#else
    if (!rc) *chip = chip_of(d->f.rm_arch, d->f.rm_impl);
#endif
    pthread_mutex_unlock(&lock);
    return rc;
}
EXPORT int nvg_nvml_DeviceGetUUID(void *h, char *uuid, unsigned length) {
    atomic_fetch_add(&calls[6], 1);
    pthread_mutex_lock(&lock);
    struct device *d; int rc = device_call(h, uuid, &d);
    if (!rc) rc = d->f.uuid_status;
    if (!rc) {
        size_t n = strlen(d->f.uuid) + 1;
        if (length < n) rc = NVG_NVML_ERROR_INSUFFICIENT_SIZE;
        else memcpy(uuid, d->f.uuid, n);
    }
    pthread_mutex_unlock(&lock);
    return rc;
}
/* ---------- what libnvoptix asks (OptiX): facts read from RM, or NVML's own error when there is none ---------- */
static int copy_out(char *out, unsigned length, const char *s) {
    size_t n = strlen(s) + 1;
    if (length < n) return NVG_NVML_ERROR_INSUFFICIENT_SIZE;
    memcpy(out, s, n); return NVG_NVML_SUCCESS;
}
EXPORT int nvg_nvml_DeviceGetName(void *h, char *name, unsigned length) {
    pthread_mutex_lock(&lock);
    struct device *d; int rc = device_call(h, name, &d);
    if (!rc) rc = d->f.name_status;
    if (!rc) rc = copy_out(name, length, d->f.name);
    pthread_mutex_unlock(&lock);
    return rc;
}
EXPORT int nvg_nvml_SystemGetDriverVersion(char *version, unsigned length) {
    pthread_mutex_lock(&lock);
    int rc = !init_count ? NVG_NVML_ERROR_UNINITIALIZED : !version ? NVG_NVML_ERROR_INVALID_ARGUMENT : !ndev ? NVG_NVML_ERROR_UNKNOWN : devs[0].f.driver_status;
    if (!rc) rc = copy_out(version, length, devs[0].f.driver);
    pthread_mutex_unlock(&lock);
    return rc;
}
/* nvmlPciInfo_t as the unversioned nvmlDeviceGetPciInfo fills it: busId[16], five words, four reserved words. */
struct nvml_pci_v1 { char bus_id[16]; uint32_t domain, bus, device, pci_device_id, pci_subsystem_id, reserved[4]; };
_Static_assert(sizeof(struct nvml_pci_v1) == 52, "nvmlPciInfo_t (v1)");
static void bus_id(const struct nvg_nvml_device_facts *f, char *out, size_t cap, int wide) {
    snprintf(out, cap, wide ? "%08X:%02X:%02X.0" : "%04X:%02X:%02X.0", f->pci_domain, f->pci_bus, f->pci_slot);
}
EXPORT int nvg_nvml_DeviceGetPciInfo(void *h, void *out) {
    pthread_mutex_lock(&lock);
    struct device *d; int rc = device_call(h, out, &d);
    if (!rc) rc = d->f.pci_status;
    if (!rc) {
        struct nvml_pci_v1 p; memset(&p, 0, sizeof p);
        bus_id(&d->f, p.bus_id, sizeof p.bus_id, 0);
        p.domain = d->f.pci_domain; p.bus = d->f.pci_bus; p.device = d->f.pci_slot;
        p.pci_device_id = d->f.pci_device_id; p.pci_subsystem_id = d->f.pci_subsystem_id;
        memcpy(out, &p, sizeof p);
    }
    pthread_mutex_unlock(&lock);
    return rc;
}
static int same_text(const char *a, const char *b) {
    for (; *a && *b; a++, b++) { int x = *a, y = *b; if (x >= 'a' && x <= 'z') x -= 32; if (y >= 'a' && y <= 'z') y -= 32; if (x != y) return 0; }
    return !*a && !*b;
}
EXPORT int nvg_nvml_DeviceGetHandleByPciBusId(const char *id, void **device) {
    pthread_mutex_lock(&lock);
    int rc = !init_count ? NVG_NVML_ERROR_UNINITIALIZED : (!id || !device) ? NVG_NVML_ERROR_INVALID_ARGUMENT : NVG_NVML_ERROR_NOT_FOUND;
    for (unsigned k = 0; rc == NVG_NVML_ERROR_NOT_FOUND && k < ndev; k++) {
        char a[16], b[24]; bus_id(&devs[k].f, a, sizeof a, 0); bus_id(&devs[k].f, b, sizeof b, 1);
        if (same_text(id, a) || same_text(id, b)) { *device = &devs[k]; rc = NVG_NVML_SUCCESS; }
    }
    pthread_mutex_unlock(&lock);
    return rc;
}
EXPORT int nvg_nvml_DeviceGetHandleByUUID(const char *uuid, void **device) {
    pthread_mutex_lock(&lock);
    int rc = !init_count ? NVG_NVML_ERROR_UNINITIALIZED : (!uuid || !device) ? NVG_NVML_ERROR_INVALID_ARGUMENT : NVG_NVML_ERROR_NOT_FOUND;
    for (unsigned k = 0; rc == NVG_NVML_ERROR_NOT_FOUND && k < ndev; k++)
        if (!devs[k].f.uuid_status && !strcmp(uuid, devs[k].f.uuid)) { *device = &devs[k]; rc = NVG_NVML_SUCCESS; }
    pthread_mutex_unlock(&lock);
    return rc;
}
struct nvml_memory { uint64_t total, free_bytes, used; };
EXPORT int nvg_nvml_DeviceGetMemoryInfo(void *h, void *out) {
    pthread_mutex_lock(&lock);
    struct device *d; int rc = device_call(h, out, &d);
    if (!rc && !backend.memory) rc = NVG_NVML_ERROR_NOT_SUPPORTED;
    struct nvml_memory m = { 0, 0, 0 };
    if (!rc) rc = backend.memory(backend.ctx, d->f.gpu_id, &m.total, &m.free_bytes);
    if (!rc && m.free_bytes > m.total) rc = NVG_NVML_ERROR_UNKNOWN;
    if (!rc) { m.used = m.total - m.free_bytes; memcpy(out, &m, sizeof m); }
    pthread_mutex_unlock(&lock);
    return rc;
}
EXPORT int nvg_nvml_DeviceGetComputeMode(void *h, int *mode) {
    pthread_mutex_lock(&lock);
    struct device *d; int rc = device_call(h, mode, &d);
    if (!rc) rc = d->f.compute_status;
    if (!rc) *mode = (int)d->f.compute_mode;
    pthread_mutex_unlock(&lock);
    return rc;
}
/* Changing the compute mode is root's in NVML; this process never is. */
EXPORT int nvg_nvml_DeviceSetComputeMode(void *h, int mode) {
    (void)mode;
    pthread_mutex_lock(&lock);
    struct device *d; int rc = device_call(h, &mode, &d);
    pthread_mutex_unlock(&lock);
    return rc ? rc : NVG_NVML_ERROR_NO_PERMISSION;
}
/* NVLink: not read from RM here, so NVML's answer for a query it cannot serve. */
static int nvlink(void *h, const void *out) {
    pthread_mutex_lock(&lock);
    struct device *d; int rc = device_call(h, out, &d);
    pthread_mutex_unlock(&lock);
    return rc ? rc : NVG_NVML_ERROR_NOT_SUPPORTED;
}
EXPORT int nvg_nvml_DeviceGetNvLinkCapability(void *h, unsigned link, int cap, unsigned *result) { (void)link; (void)cap; return nvlink(h, result); }
EXPORT int nvg_nvml_DeviceGetNvLinkState(void *h, unsigned link, int *active) { (void)link; return nvlink(h, active); }
EXPORT int nvg_nvml_DeviceGetNvLinkRemotePciInfo(void *h, unsigned link, void *pci) { (void)link; return nvlink(h, pci); }

EXPORT const char *nvg_nvml_ErrorString(int result) {
    switch (result) {
    case NVG_NVML_SUCCESS: return "Success";
    case NVG_NVML_ERROR_UNINITIALIZED: return "Uninitialized";
    case NVG_NVML_ERROR_INVALID_ARGUMENT: return "Invalid Argument";
    case NVG_NVML_ERROR_NOT_SUPPORTED: return "Not Supported";
    case NVG_NVML_ERROR_NO_PERMISSION: return "Insufficient Permissions";
    case NVG_NVML_ERROR_NOT_FOUND: return "Not Found";
    case NVG_NVML_ERROR_INSUFFICIENT_SIZE: return "Insufficient Size";
    case NVG_NVML_ERROR_DRIVER_NOT_LOADED: return "Driver Not Loaded";
    case NVG_NVML_ERROR_GPU_IS_LOST: return "GPU is lost";
    default: return "Unknown Error";
    }
}

/* ---------- export table ---------- */
#define ETBL_SLOTS (NVG_NVML_ETBL_BYTES / 8u)
static atomic_ulong unsupported_seen[(ETBL_SLOTS + 63) / 64];
static int etbl_unsupported(unsigned slot) {
    unsigned long bit = 1ul << (slot % 64), was = atomic_fetch_or(&unsupported_seen[slot / 64], bit);
    if (!(was & bit)) fprintf(stderr, "NVG_NVML_ETBL_UNSUPPORTED offset=0x%x\n", slot * 8u);
    return NVG_NVML_ERROR_NOT_SUPPORTED;
}
/* One stub per slot so the log names the offset. Names are three digits (000..319), values 1nnn - 1000. */
#define STUB(n) static int etbl_stub_##n(void) { return etbl_unsupported(1##n - 1000); }
#define D10(p) STUB(p##0) STUB(p##1) STUB(p##2) STUB(p##3) STUB(p##4) STUB(p##5) STUB(p##6) STUB(p##7) STUB(p##8) STUB(p##9)
#define A10(p) etbl_stub_##p##0, etbl_stub_##p##1, etbl_stub_##p##2, etbl_stub_##p##3, etbl_stub_##p##4, \
               etbl_stub_##p##5, etbl_stub_##p##6, etbl_stub_##p##7, etbl_stub_##p##8, etbl_stub_##p##9,
D10(00) D10(01) D10(02) D10(03) D10(04) D10(05) D10(06) D10(07) D10(08) D10(09) D10(10) D10(11) D10(12) D10(13) D10(14)
D10(15) D10(16) D10(17) D10(18) D10(19) D10(20) D10(21) D10(22) D10(23) D10(24) D10(25) D10(26) D10(27) D10(28) D10(29)
D10(30) D10(31)
static int (*const etbl_stubs[320])(void) = {
    A10(00) A10(01) A10(02) A10(03) A10(04) A10(05) A10(06) A10(07) A10(08) A10(09) A10(10) A10(11) A10(12) A10(13) A10(14)
    A10(15) A10(16) A10(17) A10(18) A10(19) A10(20) A10(21) A10(22) A10(23) A10(24) A10(25) A10(26) A10(27) A10(28) A10(29)
    A10(30) A10(31)
};
_Static_assert(ETBL_SLOTS <= 320, "one stub per export-table slot");
_Static_assert(sizeof nvg_nvml_etbl_present * 8 >= ETBL_SLOTS - 1, "presence bitmap covers every slot");
static const void *etbl[ETBL_SLOTS];
static pthread_once_t etbl_once = PTHREAD_ONCE_INIT;
static void etbl_build(void) {
    etbl[0] = (const void *)(uintptr_t)NVG_NVML_ETBL_BYTES;
    for (unsigned k = 1; k < ETBL_SLOTS; k++)
        etbl[k] = (nvg_nvml_etbl_present[(k - 1) / 8] >> ((k - 1) % 8) & 1) ? (const void *)etbl_stubs[k] : NULL;
    etbl[NVG_NVML_ETBL_CHIP_ARCH_SLOT] = (const void *)chip_architecture_id;
}
/* nvmlInternalGetExportTable(const void **table, const nvmlExportTableUuid *id): NVIDIA's is a plain 16-byte compare
 * that needs no init. Its two other tables are not implemented, so their ids are unknown here (INVALID_ARGUMENT). */
EXPORT int nvg_nvml_InternalGetExportTable(const void **table, const void *id) {
    atomic_fetch_add(&calls[7], 1);
    if (!table || !id) return NVG_NVML_ERROR_INVALID_ARGUMENT;
    if (memcmp(id, nvg_nvml_etbl_uuid, 16)) {
        const unsigned char *u = id;
        fprintf(stderr, "NVG_NVML nvmlInternalGetExportTable unknown id %02x%02x%02x%02x...\n", u[0], u[1], u[2], u[3]);
        return NVG_NVML_ERROR_INVALID_ARGUMENT;
    }
#ifdef NVG_NVML_UNVERIFIED_TABLES
    if (NVG_NVML_UNVERIFIED_TABLES) return NVG_NVML_ERROR_NOT_SUPPORTED;
#endif
    pthread_once(&etbl_once, etbl_build);
    *table = etbl;
    return NVG_NVML_SUCCESS;
}

/* ---------- module ---------- */
static const struct nvg_nvml_symbol symbols[] = {
    { "nvmlInit", (void *)nvg_nvml_Init, 0 }, { "nvmlInit_v2", (void *)nvg_nvml_Init_v2, 0 },
    { "nvmlInitWithFlags", (void *)nvg_nvml_InitWithFlags, 0 }, { "nvmlShutdown", (void *)nvg_nvml_Shutdown, 0 },
    { "nvmlDeviceGetCount", (void *)nvg_nvml_DeviceGetCount, 0 }, { "nvmlDeviceGetCount_v2", (void *)nvg_nvml_DeviceGetCount_v2, 0 },
    { "nvmlDeviceGetHandleByIndex", (void *)nvg_nvml_DeviceGetHandleByIndex, 0 },
    { "nvmlDeviceGetHandleByIndex_v2", (void *)nvg_nvml_DeviceGetHandleByIndex_v2, 0 },
    { "nvmlDeviceGetArchitecture", (void *)nvg_nvml_DeviceGetArchitecture, 0 },
    { "nvmlDeviceGetUUID", (void *)nvg_nvml_DeviceGetUUID, 0 },
    { "nvmlErrorString", (void *)nvg_nvml_ErrorString, 0 },
    { "nvmlDeviceGetName", (void *)nvg_nvml_DeviceGetName, 0 }, { "nvmlSystemGetDriverVersion", (void *)nvg_nvml_SystemGetDriverVersion, 0 },
    { "nvmlDeviceGetPciInfo", (void *)nvg_nvml_DeviceGetPciInfo, 0 },
    { "nvmlDeviceGetHandleByPciBusId", (void *)nvg_nvml_DeviceGetHandleByPciBusId, 0 },
    { "nvmlDeviceGetHandleByUUID", (void *)nvg_nvml_DeviceGetHandleByUUID, 0 },
    { "nvmlDeviceGetMemoryInfo", (void *)nvg_nvml_DeviceGetMemoryInfo, 0 },
    { "nvmlDeviceGetComputeMode", (void *)nvg_nvml_DeviceGetComputeMode, 0 }, { "nvmlDeviceSetComputeMode", (void *)nvg_nvml_DeviceSetComputeMode, 0 },
    { "nvmlDeviceGetNvLinkCapability", (void *)nvg_nvml_DeviceGetNvLinkCapability, 0 },
    { "nvmlDeviceGetNvLinkState", (void *)nvg_nvml_DeviceGetNvLinkState, 0 },
    { "nvmlDeviceGetNvLinkRemotePciInfo", (void *)nvg_nvml_DeviceGetNvLinkRemotePciInfo, 0 },
    { "nvmlInternalGetExportTable", (void *)nvg_nvml_InternalGetExportTable, 0 },
};
EXPORT int nvg_nvml_module_v1(const struct nvg_nvml_host *host, const struct nvg_nvml_symbol **out, unsigned *count) {
    if (!out || !count) return 22;
    struct nvg_nvml_backend b;
    int rc = nvg_nvml_rm_backend(host, &b);
    if (!rc) rc = nvg_nvml_set_backend(&b);
    if (rc) return rc;
    *out = symbols; *count = sizeof symbols / sizeof symbols[0];
    return 0;
}
EXPORT int nvg_nvml_describe(char *out, size_t cap) {
    char seen[ETBL_SLOTS * 7 + 1] = ""; size_t m = 0;
    for (unsigned k = 0; k < ETBL_SLOTS; k++)
        if (atomic_load(&unsupported_seen[k / 64]) >> (k % 64) & 1) {
            int w = snprintf(seen + m, sizeof seen - m, "%s\"0x%x\"", m ? "," : "", k * 8u);
            if (w > 0 && (size_t)w < sizeof seen - m) m += (size_t)w;
        }
    pthread_mutex_lock(&lock);
    int n = snprintf(out, cap, "{\"backend\":\"%s\",\"init_count\":%u,\"last_enumerate\":%d,\"devices\":[", backend.name ? backend.name : "none", init_count, last_enumerate);
    for (unsigned k = 0; k < ndev && n >= 0 && (size_t)n < cap; k++) {
        const struct nvg_nvml_device_facts *f = &devs[k].f;
        n += snprintf(out + n, cap - (size_t)n, "%s{\"gpu_id\":\"0x%x\",\"pci\":\"%04x:%02x:%02x.%x %04x:%04x\",\"arch_status\":%d,\"rm_arch\":\"0x%x\",\"rm_impl\":\"0x%x\",\"nvml_arch\":%u,\"chip\":\"0x%x\",\"uuid_status\":%d,\"uuid\":\"%s\"}",
                      k ? "," : "", f->gpu_id, f->pci_domain, f->pci_bus, f->pci_slot, f->pci_function, f->pci_vendor, f->pci_device, f->arch_status, f->rm_arch, f->rm_impl,
                      f->arch_status ? 0u : nvml_arch_of(f->rm_arch), f->arch_status ? 0u : chip_of(f->rm_arch, f->rm_impl), f->uuid_status, f->uuid_status ? "" : f->uuid);
    }
    unsigned c[8]; for (unsigned k = 0; k < 8; k++) c[k] = atomic_load(&calls[k]);
    pthread_mutex_unlock(&lock);
    if (n >= 0 && (size_t)n < cap)
        n += snprintf(out + n, cap - (size_t)n, "],\"calls\":{\"init\":%u,\"shutdown\":%u,\"count\":%u,\"handle\":%u,\"arch\":%u,\"chip\":%u,\"uuid\":%u,\"etbl\":%u},\"etbl_unsupported\":[%s]}",
                      c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7], seen);
    return n;
}
