/* SPDX-License-Identifier: GPL-3.0-only
 *
 * Stage 149: xnu-nvg's own NVML (libnvidia-ml.so.1 for the guest), written from the public NVML ABI (nvml.h,
 * 620.70.06) and the reviewed behaviour of NVIDIA's libnvidia-ml.so.620.70.06 (docs: cuda-analisis/nvml). It is
 * not NVIDIA's library: the vendor NVML is refused because its stack protector reads %fs:0x28, which Darwin x86-64
 * cannot give a guest thread.
 *
 * Two layers:
 *   - the front end (nvg_nvml.c) exports the NVML entry points with their exact C ABI and keeps NVML's rules
 *     (init reference count, handle checks, error codes, the architecture and chipId tables NVIDIA's NVML uses);
 *   - a backend gives it the facts, each read from the real RM. Today's backend (nvml_rm_backend.c) goes through
 *     the guest RM ABI (the same /dev/nvidiactl and /dev/nvidia0 path libcuda uses, with vfd.c's ownership checks).
 *     NVGRM, when it exists, plugs in as another backend with the same table.
 * Nothing here is synthesized: a fact the backend could not read is an error, never a default value. */
#ifndef NVG_NVML_H
#define NVG_NVML_H
#include <stddef.h>
#include <stdint.h>

/* nvml.h nvmlReturn_t values used here. */
enum {
    NVG_NVML_SUCCESS = 0, NVG_NVML_ERROR_UNINITIALIZED = 1, NVG_NVML_ERROR_INVALID_ARGUMENT = 2,
    NVG_NVML_ERROR_NOT_SUPPORTED = 3, NVG_NVML_ERROR_NO_PERMISSION = 4, NVG_NVML_ERROR_NOT_FOUND = 6,
    NVG_NVML_ERROR_INSUFFICIENT_SIZE = 7, NVG_NVML_ERROR_DRIVER_NOT_LOADED = 9, NVG_NVML_ERROR_GPU_IS_LOST = 15,
    NVG_NVML_ERROR_UNKNOWN = 999
};
#define NVG_NVML_DEVICE_MAX 32u
#define NVG_NVML_UUID_BYTES 96u   /* NVML_DEVICE_UUID_V2_BUFFER_SIZE (80) rounded up; RM's ASCII GID fits */

/* One GPU as the backend read it from RM. Each fact has its own status: a device whose UUID control failed still
 * reports its architecture, and the UUID call returns that status. Grows only at the end (size first). */
struct nvg_nvml_device_facts {
    uint32_t size;               /* sizeof(struct nvg_nvml_device_facts) the backend filled */
    uint32_t gpu_id;             /* RM gpuId (NV0000 CARD_INFO / ID_INFO_V2) */
    uint16_t pci_vendor, pci_device;
    uint32_t pci_domain;
    uint8_t pci_bus, pci_slot, pci_function, pad;
    int arch_status;             /* nvmlReturn_t of NV2080_CTRL_CMD_MC_GET_ARCH_INFO */
    uint32_t rm_arch, rm_impl, rm_revision;
    int uuid_status;             /* nvmlReturn_t of NV2080_CTRL_CMD_GPU_GET_GID_INFO (ASCII) */
    char uuid[NVG_NVML_UUID_BYTES];
    /* OptiX (libnvoptix asks NVML for these): each with its own status, as above */
    int name_status;             /* NV2080_CTRL_CMD_GPU_GET_NAME_STRING (ASCII) */
    char name[64];
    int pci_status;              /* NV2080_CTRL_CMD_BUS_GET_PCI_INFO */
    uint32_t pci_device_id, pci_subsystem_id;   /* RM's own packing: (device << 16) | vendor */
    int compute_status;          /* NV2080_CTRL_CMD_GPU_QUERY_COMPUTE_MODE_RULES */
    uint32_t compute_mode;       /* RM's rules value, which is nvmlComputeMode_t's (0 default .. 3 exclusive process) */
    int driver_status;           /* NV0000_CTRL_CMD_SYSTEM_GET_BUILD_VERSION_V2 */
    char driver[80];
};

/* A backend. enumerate() is called by the first nvmlInit* of a reference count; it fills up to cap devices and
 * returns an nvmlReturn_t. release() (optional) is called by the last nvmlShutdown. */
struct nvg_nvml_backend {
    uint32_t abi;                /* NVG_NVML_BACKEND_ABI */
    const char *name;
    void *ctx;
    int (*enumerate)(void *ctx, struct nvg_nvml_device_facts *out, unsigned cap, unsigned *count);
    void (*release)(void *ctx);
    /* Optional: the GPU's memory now, in bytes (NV2080_CTRL_CMD_FB_GET_INFO_V2: TOTAL_RAM_SIZE and HEAP_FREE). */
    int (*memory)(void *ctx, uint32_t gpu_id, uint64_t *total, uint64_t *free_bytes);
};
#define NVG_NVML_BACKEND_ABI 1u

/* What the host loader gives the module: the guest RM entry points of libnvg_abi.dylib. */
struct nvg_nvml_host {
    uint32_t abi;                /* NVG_NVML_HOST_ABI */
    int (*open)(const char *path, int linux_flags, unsigned mode);   /* nvg_guest_open */
    int (*ioctl)(int fd, unsigned long request, ...);                /* nvg_guest_ioctl_abi */
    int (*close)(int fd);                                            /* nvg_guest_close */
    int *(*errno_location)(void);                                    /* nvg_errno_location (guest errno) */
};
#define NVG_NVML_HOST_ABI 1u

/* An exported guest symbol: an unversioned name and its host function (SysV x86-64 on both sides). */
struct nvg_nvml_symbol { const char *name; void *address; size_t size; };

/* The module's single entry point, resolved by nvg_loader.c on the guest's first dlopen("libnvidia-ml.so.1").
 * Installs the RM backend made from host and returns the export list. 0 on success. */
int nvg_nvml_module_v1(const struct nvg_nvml_host *host, const struct nvg_nvml_symbol **symbols, unsigned *count);
/* Replaces the backend (tests, and later NVGRM). Refused (16) while NVML is initialised. */
int nvg_nvml_set_backend(const struct nvg_nvml_backend *backend);
/* The RM backend over the guest RM ABI (nvml_rm_backend.c). */
int nvg_nvml_rm_backend(const struct nvg_nvml_host *host, struct nvg_nvml_backend *out);
/* Diagnostics: the state as one JSON object (backend, init count, devices, unsupported export-table calls). */
int nvg_nvml_describe(char *out, size_t cap);
#endif
