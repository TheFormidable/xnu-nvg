/* Stage 145: libnvg_vulkan.dylib, the native ICD facade of the proprietary NVIDIA
 * Vulkan driver for in-process hosts (the NVMTL Metal plugin in a test process).
 *
 * Exports the Vulkan ICD entry points a direct consumer resolves with dlsym, plus a
 * provenance API. The vendor closure is loaded lazily, once, on the first call. A
 * refused load stays refused for the life of the process: no retry, no other
 * driver, no loader fallback. There is deliberately no vkGetInstanceProcAddr
 * export, so a consumer that wants the Khronos loader cannot mistake this for it. */
#include "nvg_inproc.h"
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>
#define EXPORT __attribute__((visibility("default")))
typedef void (*PFN_void)(void);
typedef PFN_void (*PFN_gipa)(void *, const char *);

EXPORT int32_t vk_icdNegotiateLoaderICDInterfaceVersion(uint32_t *version) {
    if (!version) return -3;                    /* VK_ERROR_INITIALIZATION_FAILED */
    if (nvg_inproc_load()) return -9;           /* VK_ERROR_INCOMPATIBLE_DRIVER */
    uint32_t v = nvg_inproc_icd_version();
    if (*version > v) *version = v;
    return *version >= 1 ? 0 : -9;
}
EXPORT PFN_void vk_icdGetInstanceProcAddr(void *instance, const char *name) {
    PFN_gipa g = (PFN_gipa)nvg_inproc_gipa();
    return g ? g(instance, name) : NULL;
}
/* Provenance: JSON identity (driver, RM, PCI, module hashes, manifest), owner of a code
 * address (which vendor module a Vulkan entry point or pipeline callback lives in). */
EXPORT const char *nvg_backend_identity_v1(void) {
    static char buf[32768]; static int done;
    if (!done) { nvg_inproc_identity(buf, sizeof buf); done = nvg_inproc_load() == 0; }
    return buf;
}
EXPORT int nvg_backend_owner_v1(const void *address, const char **module, uint64_t *offset) {
    return nvg_inproc_owner(address, module, offset);
}
EXPORT const char *nvg_backend_error_v1(void) { return nvg_inproc_error(); }
/* This facade requires a new NVGRM-only ABI before it starts the vendor ICD. */
EXPORT int nvg_backend_independent_transport_v1(void) { return 1; }
/* S3: an exported entry point of a mapped vendor module (NVIDIA's compiler, called as the ICD calls it:
 * native/inproc/nvg_s3_compile.h); NULL for a module not mapped or a name it does not export. */
EXPORT void *nvg_backend_vendor_symbol_v1(const char *module, const char *symbol) {
    return nvg_inproc_export(module, symbol);
}
/* RM descriptor lifetime counters of the bridge (opened, closed, caps_ok, open_failed,
 * close_failed, caps_failed, last_io_status). */
EXPORT int nvg_backend_rm_stats_v1(uint64_t out[7]) {
    if (nvg_inproc_load()) return -1;
    int (*stats)(uint64_t *) = (int (*)(uint64_t *))nvg_inproc_abi_symbol("nvg_nvrm_stats");
    return stats ? stats(out) : -1;
}
/* Stage 145 (zero-copy presentation). nvg_surface_vram_fd_v1: a descriptor naming plane `plane` of IOSurface
 * `surface` (`bytes` of it) for vkAllocateMemory with VkImportMemoryFdInfoKHR (OPAQUE_FD) on this ICD: the import
 * makes the surface's own video memory the allocation (NVRM SURF_VRAM + RM_DUP_OBJECT). Returns the descriptor, or -1
 * with nvg_backend_errno_v1. A successful import owns it; otherwise close it with nvg_surface_vram_close_v1.
 * nvg_surface_dirty_v1: after the GPU writes into that memory have completed, NVRM SURF_DIRTY (status in *status:
 * 0, or NVRM's 0x8000000N). Returns 0 when the escape was sent. */
EXPORT int nvg_surface_vram_fd_v1(uint32_t surface, uint32_t plane, uint64_t bytes) {
    if (nvg_inproc_load()) return -1;
    int (*f)(uint32_t, uint32_t, uint64_t) = (int (*)(uint32_t, uint32_t, uint64_t))nvg_inproc_abi_symbol("nvg_guest_surface_token");
    return f ? f(surface, plane, bytes) : -1;
}
/* B5 (device rebuild): vfd.c nvg_vfd_cpu_rebind / nvg_vfd_cpu_unbind. 0 or an errno. */
EXPORT int nvg_backend_cpu_rebind_v1(uint64_t old, uint64_t now, uint64_t bytes) {
    if (nvg_inproc_load()) return 5;
    int (*f)(uint64_t, uint64_t, uint64_t) = (int (*)(uint64_t, uint64_t, uint64_t))nvg_inproc_abi_symbol("nvg_vfd_cpu_rebind");
    return f ? f(old, now, bytes) : 95;
}
EXPORT int nvg_backend_cpu_unbind_v1(uint64_t old, uint64_t bytes) {
    if (nvg_inproc_load()) return 5;
    int (*f)(uint64_t, uint64_t) = (int (*)(uint64_t, uint64_t))nvg_inproc_abi_symbol("nvg_vfd_cpu_unbind");
    return f ? f(old, bytes) : 95;
}
/* vfd.c nvg_vfd_cpu_hold: the freed range stays the app's until the rebind */
EXPORT int nvg_backend_cpu_hold_v1(uint64_t old, uint64_t bytes, int alias) {
    if (nvg_inproc_load()) return 5;
    int (*f)(uint64_t, uint64_t, int) = (int (*)(uint64_t, uint64_t, int))nvg_inproc_abi_symbol("nvg_vfd_cpu_hold");
    return f ? f(old, bytes, alias) : 95;
}
/* B5: the ICD's descriptors are the facade's (guest_fd.c): dup and close them there, never with libc's */
EXPORT int nvg_backend_fd_dup_v1(int fd) {
    if (nvg_inproc_load()) return -1;
    int (*f)(int) = (int (*)(int))nvg_inproc_abi_symbol("nvg_guest_dup_abi");
    return f ? f(fd) : -1;
}
EXPORT int nvg_backend_fd_close_v1(int fd) {
    if (nvg_inproc_load()) return -1;
    int (*f)(int) = (int (*)(int))nvg_inproc_abi_symbol("nvg_guest_close");
    return f ? f(fd) : -1;
}
EXPORT int nvg_surface_vram_close_v1(int fd) {
    if (nvg_inproc_load()) return -1;
    int (*f)(int) = (int (*)(int))nvg_inproc_abi_symbol("nvg_guest_close");
    return f ? f(fd) : -1;
}
EXPORT int nvg_surface_dirty_v1(uint32_t surface, uint32_t plane, uint32_t block, uint32_t *status) {
    if (!status || nvg_inproc_load()) return -1;
    int (*f)(uint32_t, uint32_t, uint32_t, uint32_t *) =
        (int (*)(uint32_t, uint32_t, uint32_t, uint32_t *))nvg_inproc_abi_symbol("nvg_guest_surface_dirty");
    return f ? f(surface, plane, block, status) : -1;
}
/* nvg_surface_refresh_v1: the grant again for a reader whose IOSurface seed moved (the kernel first brings the plane's
 * video memory up to date with the CPU's writes). *status as above, *block the video memory's name (another one: it
 * moved, the import is stale). Returns 0 when the escape was sent. */
EXPORT int nvg_surface_refresh_v1(uint32_t surface, uint32_t plane, uint64_t bytes, uint32_t *status, uint32_t *block) {
    if (!status || !block || nvg_inproc_load()) return -1;
    int (*f)(uint32_t, uint32_t, uint64_t, uint32_t *, uint32_t *) =
        (int (*)(uint32_t, uint32_t, uint64_t, uint32_t *, uint32_t *))nvg_inproc_abi_symbol("nvg_guest_surface_refresh");
    return f ? f(surface, plane, bytes, status, block) : -1;
}
EXPORT int nvg_backend_errno_v1(void) {
    int *(*f)(void) = (int *(*)(void))nvg_inproc_abi_symbol("nvg_errno_location");
    return f ? *f() : 0;
}
/* Stage 146: state of the optional libcuda.so.1 module, fresh on every call (JSON). Loads the base closure
 * if needed but never the optional module itself: only the vendor closure's own dlopen does that. */
EXPORT int nvg_backend_optional_v1(char *out, size_t cap) {
    if (!out || !cap || nvg_inproc_load()) return -1;
    return nvg_inproc_optional(out, cap);
}
/* Stage 149: the guest's own dlopen/dlsym/dlerror (link_bridge.c), for probes that drive an optional
 * module (NVML, NGX) exactly as a vendor module would: same namespace, same deferred loading, same
 * manifests. Nothing is resolved outside the guest link registry. */
EXPORT void *nvg_backend_guest_dlopen_v1(const char *name) {
    if (!name || nvg_inproc_load_for(name)) return NULL;
    void *(*dl)(const char *, int) = (void *(*)(const char *, int))nvg_inproc_abi_symbol("nvg_dlopen");
    return dl ? dl(name, 2) : NULL;
}
EXPORT void *nvg_backend_guest_dlsym_v1(void *handle, const char *name) {
    if (!handle || !name || nvg_inproc_load()) return NULL;
    void *(*sym)(void *, const char *) = (void *(*)(void *, const char *))nvg_inproc_abi_symbol("nvg_dlsym");
    return sym ? sym(handle, name) : NULL;
}
/* The vendor directory of this runtime (NGX's snippet directory, metal/core/nvg_ngx.h); NULL before it loaded. */
EXPORT const char *nvg_backend_driver_dir_v1(void) {
    if (nvg_inproc_load()) return NULL;
    return nvg_inproc_driver_dir();
}
EXPORT const char *nvg_backend_guest_dlerror_v1(void) {
    char *(*err)(void) = (char *(*)(void))nvg_inproc_abi_symbol("nvg_dlerror");
    return err ? err() : NULL;
}
/* Stage 146, NGI draft §8 (nvg_module_load): load an optional module explicitly, through the same link
 * namespace and the same deferred path the vendor's own dlopen takes. Only "cuda" exists. 0 loaded;
 * -2 unknown name; -1 refused (nvg_backend_optional_v1 says why). Never falls back to anything. */
EXPORT int nvg_module_load_v0(const char *name) {
    if (!name || strcmp(name, "cuda")) return -2;
    if (nvg_inproc_load()) return -1;
    void *(*dl)(const char *, int) = (void *(*)(const char *, int))nvg_inproc_abi_symbol("nvg_dlopen");
    return dl && dl("libcuda.so.1", 2) ? 0 : -1;
}
