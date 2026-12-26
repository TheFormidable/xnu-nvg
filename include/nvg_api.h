/* SPDX-License-Identifier: GPL-3.0-only
 *
 * NGI (NVG Graphics Interface) v1, DRAFT: the one contract between the Metal implementation (NVGMetal: frontal +
 * nvg-core) and xnu-nvg. Design: 2508c38b:docs/historico/diseno/03-interfaz-plugin-xnu-nvg.md.
 *
 * Two planes:
 *   commands  NVIDIA's Vulkan 1.4 driver, reached through nvg_runtime_vk() (no Khronos loader).
 *   control   the nvg_* functions below, for what Vulkan does not cover.
 *
 * Rules (binding for every implementation of this header):
 *   - No generic escape: no function takes an ioctl number, an RM escape, a raw RM handle or a pointer into NVIDIA's
 *     internal structures.
 *   - No fallback: a failure returns a negative code and nvg_runtime_error() says why; nothing picks another driver.
 *   - One ELF runtime per process, shared by graphics, CUDA, NGX/DLSS and video (decision of 2026-12-03): optional
 *     modules join the same link registry, vfd table and RMT connection; they never open a second runtime.
 *   - Every struct starts with {type, size}; a caller sets size = sizeof(struct) of the header it was built with and
 *     the implementation reads/writes only that many bytes.
 *
 * Status: declarations only. Nothing here is implemented yet; the existing exports of libnvg_vulkan.dylib
 * (vk_icd*, nvg_backend_*_v1) are unchanged. Vulkan handles are spelled as opaque integers so this header does not
 * need vulkan.h. */
#ifndef NVG_API_H
#define NVG_API_H
#include <stddef.h>
#include <stdint.h>

#define NVG_API_VERSION_MAJOR 1u
#define NVG_API_VERSION_MINOR 0u
#define NVG_API_VERSION ((NVG_API_VERSION_MAJOR << 16) | NVG_API_VERSION_MINOR)

typedef int32_t nvg_result;          /* 0 success; < 0: -errno (Linux numbering, as vfd uses) or an NVG_E_* code */
#define NVG_OK                  0
#define NVG_E_REFUSED         (-1000) /* the runtime refused to load (manifest, closure, version); see the error text */
#define NVG_E_UNSUPPORTED     (-1001) /* the driver, kernel or module does not offer this; never emulated */
#define NVG_E_ABI_MISMATCH    (-1002) /* a struct, binding ABI or shader contract version this runtime does not take */
#define NVG_E_DEVICE_LOST     (-1003)
#define NVG_E_NOT_LOADED      (-1004) /* an optional module that was not loaded */

typedef uint64_t nvg_vk_handle;      /* VkInstance/VkDevice/VkSemaphore/VkDeviceMemory... as an integer */
typedef struct nvg_runtime nvg_runtime;
typedef struct nvg_shader nvg_shader;
typedef struct nvg_surface_lease nvg_surface_lease;
typedef struct nvg_module nvg_module;

/* Struct types (the `type` member). */
enum nvg_struct_type {
    NVG_STRUCT_RUNTIME_OPEN_INFO = 1, NVG_STRUCT_VK_ENTRY = 2, NVG_STRUCT_IDENTITY = 3, NVG_STRUCT_CAPS = 4,
    NVG_STRUCT_SHADER_BLOB = 5, NVG_STRUCT_SHADER_STAGE = 6, NVG_STRUCT_MEM_TOKEN = 7, NVG_STRUCT_SURFACE_IMPORT = 8,
    NVG_STRUCT_HEALTH = 9, NVG_STRUCT_TELEMETRY = 10, NVG_STRUCT_COMPILER_ENTRY = 11, NVG_STRUCT_SURFACE_ENTRY = 12,
    NVG_STRUCT_EGL_ENTRY = 13, NVG_STRUCT_REBUILD_ENTRY = 14
};
typedef struct nvg_header { uint32_t type, size; } nvg_header;

/* ---- 4.1 start and identity ------------------------------------------------------------------------------------ */
typedef struct nvg_runtime_open_info {
    nvg_header h;
    uint32_t api_version;            /* NVG_API_VERSION the caller was built with */
    uint32_t binding_abi;            /* NVG_BINDING_ABI_VERSION (nvg_binding_abi.h) */
    uint32_t flags;                  /* NVG_OPEN_STRICT: refuse anything not VERIFIED (MetalTest) */
    uint32_t reserved;
    const char *client;              /* "nvgmetal", "nvgvideo", "metaltest", ... for the report */
} nvg_runtime_open_info;
#define NVG_OPEN_STRICT 0x1u

typedef struct nvg_vk_entry {
    nvg_header h;
    uint32_t icd_interface_version;
    uint32_t reserved;
    void *(*get_instance_proc_addr)(nvg_vk_handle instance, const char *name);  /* the vendor's, through the facade */
} nvg_vk_entry;

typedef struct nvg_identity {
    nvg_header h;
    char manifest_sha256[65];
    char driver_version[24];         /* "620.70.06" */
    char rmt_adapter[24];            /* "xnvg-v1" */
    uint32_t pci_vendor, pci_device;
    uint32_t rmt_version, ngi_version;
    char json[4096];                 /* full identity, superset of nvg_backend_identity_v1 */
} nvg_identity;

/* Capabilities of the driver as reported by the driver itself, never assumed. Strings are owned by the runtime and
 * live until nvg_runtime_close. */
typedef struct nvg_caps {
    nvg_header h;
    uint32_t vk_api_version;
    uint32_t device_extension_count;
    const char *const *device_extensions;     /* names */
    const uint32_t *device_extension_versions;
    uint32_t binding_abi_min, binding_abi_max;
    uint32_t modules_available;               /* NVG_MODULE_* bits: closures present and verified on disk */
    uint32_t rmt_caps;                        /* RMT_CAP_* (rmt_abi.h) */
} nvg_caps;
#define NVG_MODULE_CUDA  0x1u
#define NVG_MODULE_VIDEO 0x2u

nvg_result nvg_runtime_open(const nvg_runtime_open_info *info, nvg_runtime **out);
void       nvg_runtime_close(nvg_runtime *rt);
const char *nvg_runtime_error(const nvg_runtime *rt);
nvg_result nvg_runtime_vk(nvg_runtime *rt, nvg_vk_entry *out);
/* One of the runtime's own nvg_backend_*_v1 exports (the runtime is loaded RTLD_LOCAL, so RTLD_DEFAULT does not see
 * them): the guest dlopen/dlsym and the driver directory NGX needs (metal/core/nvg_ngx.h). NULL for any other name. */
void *nvg_runtime_backend_symbol(nvg_runtime *rt, const char *name);
nvg_result nvg_runtime_identity(nvg_runtime *rt, nvg_identity *out);
nvg_result nvg_runtime_caps(nvg_runtime *rt, nvg_caps *out);

/* NVIDIA's own shader compiler, from the runtime's ELF closure, for AIR -> NVVM -> S3 in the caller's process
 * (native/inproc/nvg_s3_compile.h): exactly the two entry points nvg_s3_compiler_create takes, typed, never a generic
 * symbol lookup. NVG_E_UNSUPPORTED when the facade does not export them (an older facade). */
typedef struct nvg_compiler_entry {
    nvg_header h;
    void *(*glv_lookup)(const char *name);                                       /* glvkspirv __nvvm_p9Q27wN5qg */
    int (*compiler_interface)(uint64_t id, const uint64_t *version, void **iface); /* gpucomp nvGetCompilerInterface */
} nvg_compiler_entry;
nvg_result nvg_runtime_compiler(nvg_runtime *rt, nvg_compiler_entry *out);
/* An IOSurface plane's own video memory as Vulkan memory of this driver (design [05], Stage 145's surface token): the
 * facade's existing entry points, typed. vram_fd returns a descriptor for vkAllocateMemory with VkImportMemoryFdInfoKHR
 * (OPAQUE_FD) whose import is `bytes` of plane `plane` of IOSurface `surface` (the kernel grants it to this process:
 * The reference driver's NVRM, or NVGAccelerator under NVGRM), or -1 with error() saying why (a Linux errno). A successful import
 * owns the descriptor; otherwise vram_close closes it. NVG_E_UNSUPPORTED when the facade does not export them. */
typedef struct nvg_surface_entry {
    nvg_header h;
    int (*vram_fd)(uint32_t surface, uint32_t plane, uint64_t bytes);
    int (*vram_close)(int fd);
    int (*error)(void);
    /* the grant again for a reader whose IOSurface seed moved: the kernel first brings the plane's video memory up to
     * date with the CPU's writes. 0 when the request reached the kernel (*status its answer, *block the video memory's
     * name: another one means the plane moved), or -1 with error(). */
    int (*refresh)(uint32_t surface, uint32_t plane, uint64_t bytes, uint32_t *status, uint32_t *block);
    /* the GPU wrote the plane's video memory (named `block`, from refresh) and finished: the kernel takes it as the
     * newest copy. Return and *status as refresh. Added at the end: filled only when h.size covers it. */
    int (*dirty)(uint32_t surface, uint32_t plane, uint32_t block, uint32_t *status);
} nvg_surface_entry;
nvg_result nvg_runtime_surface(nvg_runtime *rt, nvg_surface_entry *out);
/* Device rebuild after a lost VkDevice (B5): cpu_rebind makes the app's old CPU address `old` (page aligned, the old
 * device's mapping of memory already freed) show the new device's mapping `now` of the same imported pages: 0, 16 when
 * the range holds another mapping, else an errno. cpu_unbind ends that alias (before the new mapping ends). */
typedef struct nvg_rebuild_entry {
    nvg_header h;
    int (*cpu_rebind)(uint64_t old, uint64_t now, uint64_t bytes);
    int (*cpu_unbind)(uint64_t old, uint64_t bytes);
    /* the ICD's descriptors (vkGetMemoryFdKHR) live in the facade's table, not the process's: their dup and close.
     * dup: the new descriptor or -1; close: 0 or -1. Added at the end: filled only when h.size covers them. */
    int (*fd_dup)(int fd);
    int (*fd_close)(int fd);
    /* right after the old device's memory mapped at `old` is freed: that range stays reserved (nothing else can be mapped
     * there) until cpu_rebind replaces it, or cpu_unbind gives it back. alias: `old` holds the alias an earlier
     * cpu_rebind made (replaced in place). 0, 16 when the range was already taken, else an errno. Added at the end:
     * filled only when h.size covers it. */
    int (*cpu_hold)(uint64_t old, uint64_t bytes, int alias);
} nvg_rebuild_entry;
nvg_result nvg_runtime_rebuild(nvg_runtime *rt, nvg_rebuild_entry *out);
/* NVIDIA's own EGL/GL (NVGGL): the EGL vendor entry point of libEGL_nvidia from the runtime's ELF closure, typed as
 * the EGL vendor ABI declares it (gl/egl/nvg_eglabi.h: version, exports, vendor, imports). The caller plays libEGL
 * for this one vendor; libnvidia-eglcore is loaded by the vendor itself. NVG_E_UNSUPPORTED when absent. */
typedef struct nvg_egl_entry {
    nvg_header h;
    unsigned int (*egl_main)(uint32_t version, const void *exports, void *vendor, void *imports);
} nvg_egl_entry;
nvg_result nvg_runtime_egl(nvg_runtime *rt, nvg_egl_entry *out);

/* ---- 4.2 shaders (design §5): AIR -> NVVM into NVIDIA's compiler -------------------------------------------------- */
enum nvg_shader_stage { NVG_STAGE_VERTEX = 0, NVG_STAGE_FRAGMENT = 1, NVG_STAGE_COMPUTE = 2, NVG_STAGE_OBJECT = 3,
                        NVG_STAGE_MESH = 4 };
typedef struct nvg_shader_blob {
    nvg_header h;
    uint8_t identity[32];            /* SHA-256 of AIR function + constants + compile options + binding ABI version */
    uint32_t stage, binding_abi;
    const char *entry;
    const void *nvvm; size_t nvvm_size;          /* NVVM SOLID bitcode from air2nvvm */
    const void *contract; size_t contract_size;  /* interface derived from AIR reflection (bindings, I/O, local size) */
    uint32_t fast_math, math_mode;               /* from MTLCompileOptions; fast variants only when these allow it */
} nvg_shader_blob;
/* Which import path the runtime used for a shader (reported, never chosen silently). S1 is provisional by decision of
 * 2026-12-03: the final architecture (S2/S3) contains no SPIR-V at all. */
enum nvg_shader_route { NVG_ROUTE_S0_INTERPOSE_FNV = 0, NVG_ROUTE_S1_CARRIER_SPIRV = 1, NVG_ROUTE_S2_GLVC = 2,
                        NVG_ROUTE_S3_BINARY = 3 };
typedef struct nvg_shader_stage_info {
    nvg_header h;
    uint32_t route;                  /* enum nvg_shader_route */
    uint32_t reserved;
    nvg_vk_handle module;            /* VkShaderModule (S0-S2) or 0 */
    const void *binary; size_t binary_size;      /* S3 only */
    const char *entry;
} nvg_shader_stage_info;
nvg_result nvg_shader_import(nvg_runtime *rt, nvg_vk_handle device, const nvg_shader_blob *blob, nvg_shader **out);
nvg_result nvg_shader_stage(nvg_shader *s, nvg_shader_stage_info *out);
void       nvg_shader_release(nvg_shader *s);

/* ---- 4.3 external memory and IOSurface (design [05]) ------------------------------------------------------------- */
typedef struct nvg_mem_token { nvg_header h; uint64_t token; uint64_t size; } nvg_mem_token;   /* a vfd token, not an fd */
typedef struct nvg_surface_import_info {
    nvg_header h;
    uint32_t iosurface_id, plane;
    uint32_t vk_format, reserved;
    uint64_t drm_modifier;           /* exact layout; an inexpressible layout fails the import, never guessed */
    uint64_t row_pitch;
} nvg_surface_import_info;
nvg_result nvg_mem_export(nvg_vk_handle device, nvg_vk_handle memory, nvg_mem_token *out);
nvg_result nvg_mem_import(nvg_vk_handle device, const nvg_mem_token *token, uint32_t memory_type,
                          nvg_vk_handle *out_memory);
nvg_result nvg_surface_import(nvg_runtime *rt, nvg_vk_handle device, const nvg_surface_import_info *info,
                              nvg_surface_lease **out, nvg_vk_handle *out_image);
nvg_result nvg_surface_publish(nvg_surface_lease *lease, nvg_vk_handle timeline, uint64_t value);
void       nvg_surface_release(nvg_surface_lease *lease);

/* ---- 4.4 health, recovery, telemetry (design [07]) --------------------------------------------------------------- */
enum nvg_power { NVG_POWER_UNKNOWN = 0, NVG_POWER_RUNNING = 1, NVG_POWER_SUSPENDED = 2, NVG_POWER_LOST = 3 };
typedef struct nvg_xid_event { uint64_t time_ns; uint32_t xid, channel; } nvg_xid_event;
typedef struct nvg_health {
    nvg_header h;
    uint32_t power;                  /* enum nvg_power */
    uint32_t xid_count;              /* machine-wide, as the kernel counts it */
    uint32_t event_count;            /* valid entries in events[] (most recent last) */
    uint32_t reserved;
    nvg_xid_event events[16];
} nvg_health;
typedef void (*nvg_health_cb)(void *ctx, const nvg_health *now);
/* A measured value that could not be read is NVG_UNMEASURED, never 0. */
#define NVG_UNMEASURED UINT64_MAX
typedef struct nvg_telemetry {
    nvg_header h;
    uint64_t gr_clock_khz, mem_clock_khz, power_mw, temp_mc, vram_used_bytes, vram_total_bytes, gpu_util_permille;
    uint64_t rm_objects_live, rm_escapes_total, mapped_bytes, locked_pages;
} nvg_telemetry;
nvg_result nvg_health_query(nvg_runtime *rt, nvg_health *out);
nvg_result nvg_health_subscribe(nvg_runtime *rt, nvg_health_cb cb, void *ctx);
nvg_result nvg_telemetry_snapshot(nvg_runtime *rt, nvg_telemetry *out);

/* ---- 4.5 optional modules, loaded on demand into the same runtime ------------------------------------------------ */
nvg_result nvg_module_load(nvg_runtime *rt, uint32_t module /* NVG_MODULE_* */, nvg_module **out);
void      *nvg_module_symbol(nvg_module *m, const char *name);   /* e.g. cuInit from the shared link registry */

#endif
