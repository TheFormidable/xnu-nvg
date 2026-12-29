/* SPDX-License-Identifier: GPL-3.0-only
 *
 * NGI v1, first slice (design 08 M1): nvg_runtime_open/close/error/vk/identity/caps over the existing in-process
 * facade, without changing it. It dlopens libnvg_vulkan.dylib (the same file MetalTest and the reference driver's proprietary route
 * load), negotiates the ICD interface, and reads identity and capabilities from the driver itself: one VkInstance, the
 * one physical device, its API version and device extensions. No VkDevice, no submission.
 *
 * The rest of nvg_api.h (shaders, memory, surfaces, health, telemetry, modules) is not in this file: those functions
 * are not exported yet, so a client that needs them fails at link time instead of getting an emulated answer.
 *
 * Facade path: $NVG_RUNTIME_LIB, else libnvg_vulkan.dylib next to this library (dladdr).
 * Build (macOS):  xcrun clang -std=c11 -O2 -Wall -Wextra -Werror -dynamiclib -I<vulkan include> -I../../include \
 *                   nvg_ngi.c -o libnvg_ngi.dylib
 * Test (macOS):   native/inproc/test_nvg_ngi.c */
#define VK_NO_PROTOTYPES
#define _GNU_SOURCE 1
#include <stddef.h>
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvg_api.h"
#include "nvg_binding_abi.h"

#define EXPORT __attribute__((visibility("default")))
typedef PFN_vkVoidFunction (*PFN_icd_gipa)(VkInstance, const char *);

struct nvg_runtime {
    void *lib;
    PFN_icd_gipa gipa;
    uint32_t icd_interface;
    VkInstance instance;
    VkPhysicalDevice pd;
    uint32_t api_version;
    uint32_t ext_n;
    char **ext_names;
    uint32_t *ext_versions;
    const char *identity_json;           /* owned by the facade */
    char err[512];
};

/* An error before a runtime exists has nowhere to live but here; nvg_runtime_error(NULL) returns it. */
static char open_err[512];

static nvg_result fail(nvg_runtime *rt, nvg_result code, const char *fmt, const char *arg) {
    char *dst = rt ? rt->err : open_err;
    snprintf(dst, sizeof rt->err, fmt, arg ? arg : "");
    return code;
}

static int header_ok(const void *s, uint32_t type, size_t min) {
    const nvg_header *h = s;
    return h && h->type == type && h->size >= min;
}

static const char *facade_path(char *buf, size_t n) {
    const char *env = getenv("NVG_RUNTIME_LIB");
    if (env && *env) return env;
    Dl_info di;
    if (!dladdr((void *)&facade_path, &di) || !di.dli_fname) return NULL;
    const char *slash = strrchr(di.dli_fname, '/');
    size_t dir = slash ? (size_t)(slash - di.dli_fname) : 0;
    if (snprintf(buf, n, "%.*s%slibnvg_vulkan.dylib", (int)dir, di.dli_fname, slash ? "/" : "") >= (int)n) return NULL;
    /* a link to the facade (NVGMetal.bundle's Contents/MacOS) is opened by its real path, so the facade finds its
     * manifest and vendor closure next to itself (nvg_loader.c locate) */
    char real[PATH_MAX];
    if (realpath(buf, real) && strlen(real) < n) memcpy(buf, real, strlen(real) + 1);
    return buf;
}

/* "key": "value" or "key": value from the facade's identity JSON (flat keys only). */
static int json_field(const char *json, const char *key, char *out, size_t n) {
    char pat[64];
    snprintf(pat, sizeof pat, "\"%s\"", key);
    const char *p = json ? strstr(json, pat) : NULL;
    if (!p) return 0;
    p = strchr(p + strlen(pat), ':');
    if (!p) return 0;
    while (*++p == ' ') {}
    int quoted = *p == '"';
    if (quoted) p++;
    size_t i = 0;
    while (p[i] && i + 1 < n && (quoted ? p[i] != '"' : (p[i] != ',' && p[i] != '}' && p[i] != ' '))) { out[i] = p[i]; i++; }
    out[i] = 0;
    return i > 0;
}

EXPORT const char *nvg_runtime_error(const nvg_runtime *rt) { return rt ? rt->err : open_err; }

EXPORT void nvg_runtime_close(nvg_runtime *rt) {
    if (!rt) return;
    if (rt->instance) {
        PFN_vkDestroyInstance di = (PFN_vkDestroyInstance)rt->gipa(rt->instance, "vkDestroyInstance");
        if (di) di(rt->instance, NULL);
    }
    for (uint32_t i = 0; i < rt->ext_n; i++) free(rt->ext_names[i]);
    free(rt->ext_names);
    free(rt->ext_versions);
    /* The facade stays loaded: it owns the ELF runtime of the process, which other clients may share. */
    free(rt);
}

EXPORT nvg_result nvg_runtime_open(const nvg_runtime_open_info *info, nvg_runtime **out) {
    if (!out || !header_ok(info, NVG_STRUCT_RUNTIME_OPEN_INFO, sizeof *info)) return fail(NULL, -EINVAL, "bad open info%s", NULL);
    *out = NULL;
    if ((info->api_version >> 16) != NVG_API_VERSION_MAJOR)
        return fail(NULL, NVG_E_ABI_MISMATCH, "caller built for another NGI major version%s", NULL);
    if (info->binding_abi != NVG_BINDING_ABI_VERSION)
        return fail(NULL, NVG_E_ABI_MISMATCH, "binding ABI mismatch%s", NULL);
    nvg_runtime *rt = calloc(1, sizeof *rt);
    if (!rt) return fail(NULL, -ENOMEM, "out of memory%s", NULL);
    char buf[1024];
    const char *path = facade_path(buf, sizeof buf);
    if (!path) { free(rt); return fail(NULL, NVG_E_REFUSED, "cannot locate libnvg_vulkan.dylib%s", NULL); }
    rt->lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!rt->lib) { fail(NULL, NVG_E_REFUSED, "dlopen: %s", dlerror()); free(rt); return NVG_E_REFUSED; }
    VkResult (*neg)(uint32_t *) = (VkResult (*)(uint32_t *))dlsym(rt->lib, "vk_icdNegotiateLoaderICDInterfaceVersion");
    rt->gipa = (PFN_icd_gipa)dlsym(rt->lib, "vk_icdGetInstanceProcAddr");
    const char *(*identity)(void) = (const char *(*)(void))dlsym(rt->lib, "nvg_backend_identity_v1");
    if (!neg || !rt->gipa || !identity) { free(rt); return fail(NULL, NVG_E_REFUSED, "facade lacks the ICD or identity exports%s", NULL); }
    int (*independent)(void) = (int (*)(void))dlsym(rt->lib, "nvg_backend_independent_transport_v1");
    if (!independent || independent() != 1) {
        dlclose(rt->lib); free(rt);
        return fail(NULL, NVG_E_REFUSED, "legacy facade refused: independent NVGRM transport required%s", NULL);
    }
    rt->identity_json = identity();
    char v[32] = "";
    if (!json_field(rt->identity_json, "backend", v, sizeof v) || strcmp(v, "nvidia-proprietary")) {
        const char *id = rt->identity_json; free(rt);
        return fail(NULL, NVG_E_REFUSED, "facade backend is not nvidia-proprietary: %s", id);
    }
    if ((info->flags & NVG_OPEN_STRICT) && (!json_field(rt->identity_json, "state", v, sizeof v) || strcmp(v, "ready"))) {
        free(rt); return fail(NULL, NVG_E_REFUSED, "strict open: facade state is not ready (%s)", v);
    }
    rt->icd_interface = 5;
    VkResult nr = neg(&rt->icd_interface);
    if (nr != VK_SUCCESS || rt->icd_interface < 5) {
        /* the facade's own reason (nvg_inproc_error: manifest, vendor closure, RM bridge...), so a process that
         * cannot load the runtime (WindowServer: another user, sandbox) says why */
        const char *(*ferr)(void) = (const char *(*)(void))dlsym(rt->lib, "nvg_backend_error_v1");
        const char *why = ferr ? ferr() : NULL;
        char detail[480];
        snprintf(detail, sizeof detail, " (VkResult %d, interface %u, facade %s: %s)", (int)nr, rt->icd_interface, path,
                 why && *why ? why : "no reason given");
        free(rt); return fail(NULL, NVG_E_REFUSED, "ICD interface negotiation failed%s", detail);
    }
    PFN_vkCreateInstance ci = (PFN_vkCreateInstance)rt->gipa(NULL, "vkCreateInstance");
    VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, info->client ? info->client : "ngi", 1, "nvg-ngi", 1,
                              VK_API_VERSION_1_4 };
    VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &app, 0, NULL, 0, NULL };
    if (!ci || ci(&ici, NULL, &rt->instance) != VK_SUCCESS) {
        rt->instance = VK_NULL_HANDLE; nvg_runtime_close(rt);
        return fail(NULL, NVG_E_REFUSED, "vkCreateInstance failed%s", NULL);
    }
    PFN_vkEnumeratePhysicalDevices epd = (PFN_vkEnumeratePhysicalDevices)rt->gipa(rt->instance, "vkEnumeratePhysicalDevices");
    PFN_vkGetPhysicalDeviceProperties gp = (PFN_vkGetPhysicalDeviceProperties)rt->gipa(rt->instance, "vkGetPhysicalDeviceProperties");
    PFN_vkEnumerateDeviceExtensionProperties ede =
        (PFN_vkEnumerateDeviceExtensionProperties)rt->gipa(rt->instance, "vkEnumerateDeviceExtensionProperties");
    uint32_t n = 0;
    if (!epd || !gp || !ede || epd(rt->instance, &n, NULL) != VK_SUCCESS || n != 1) {
        nvg_runtime_close(rt); return fail(NULL, NVG_E_UNSUPPORTED, "expected exactly one NVIDIA physical device%s", NULL);
    }
    epd(rt->instance, &n, &rt->pd);
    VkPhysicalDeviceProperties props;
    gp(rt->pd, &props);
    rt->api_version = props.apiVersion;
    if (props.vendorID != 0x10de) { nvg_runtime_close(rt); return fail(NULL, NVG_E_REFUSED, "physical device is not NVIDIA%s", NULL); }
    if (ede(rt->pd, NULL, &rt->ext_n, NULL) != VK_SUCCESS) { nvg_runtime_close(rt); return fail(NULL, NVG_E_REFUSED, "extension query failed%s", NULL); }
    VkExtensionProperties *e = calloc(rt->ext_n ? rt->ext_n : 1, sizeof *e);
    rt->ext_names = calloc(rt->ext_n ? rt->ext_n : 1, sizeof *rt->ext_names);
    rt->ext_versions = calloc(rt->ext_n ? rt->ext_n : 1, sizeof *rt->ext_versions);
    uint32_t got = rt->ext_n;
    if (!e || !rt->ext_names || !rt->ext_versions || ede(rt->pd, NULL, &got, e) != VK_SUCCESS || got != rt->ext_n) {
        free(e); rt->ext_n = 0; nvg_runtime_close(rt); return fail(NULL, NVG_E_REFUSED, "extension query failed%s", NULL);
    }
    for (uint32_t i = 0; i < rt->ext_n; i++) {
        rt->ext_names[i] = strdup(e[i].extensionName);
        rt->ext_versions[i] = e[i].specVersion;
        if (!rt->ext_names[i]) { free(e); rt->ext_n = i; nvg_runtime_close(rt); return fail(NULL, -ENOMEM, "out of memory%s", NULL); }
    }
    free(e);
    *out = rt;
    return NVG_OK;
}

EXPORT void *nvg_runtime_backend_symbol(nvg_runtime *rt, const char *name)
{
    static const char *const ok[] = { "nvg_backend_guest_dlopen_v1", "nvg_backend_guest_dlsym_v1", "nvg_backend_guest_dlerror_v1",
                                      "nvg_backend_driver_dir_v1" };
    if (!rt || !rt->lib || !name) return NULL;
    for (size_t i = 0; i < sizeof ok / sizeof *ok; i++) if (!strcmp(name, ok[i])) return dlsym(rt->lib, name);
    return NULL;
}

/* The vendor closure's SONAMEs carry the NVIDIA release the facade was built for (native/build_inproc.sh); the build
 * passes the same NVG_DEFAULT_DRIVER_VERSION here, else the repository's default release (driver_versions.py). */
#ifdef NVG_DEFAULT_DRIVER_VERSION
#define NVG_NGI_DRIVER_VERSION NVG_DEFAULT_DRIVER_VERSION
#else
#define NVG_NGI_DRIVER_VERSION "620.85.02"
#endif

nvg_result nvg_runtime_vk(nvg_runtime *rt, nvg_vk_entry *out) {
    if (!rt || !header_ok(out, NVG_STRUCT_VK_ENTRY, sizeof *out)) return -EINVAL;
    out->icd_interface_version = rt->icd_interface;
    out->get_instance_proc_addr = (void *(*)(nvg_vk_handle, const char *))(void *)rt->gipa;
    return NVG_OK;
}

EXPORT nvg_result nvg_runtime_compiler(nvg_runtime *rt, nvg_compiler_entry *out) {
    if (!rt || !header_ok(out, NVG_STRUCT_COMPILER_ENTRY, sizeof *out)) return -EINVAL;
    void *(*vs)(const char *, const char *) = (void *(*)(const char *, const char *))dlsym(rt->lib, "nvg_backend_vendor_symbol_v1");
    if (!vs) return fail(rt, NVG_E_UNSUPPORTED, "the facade does not export its vendor symbols%s", NULL);
    out->glv_lookup = (void *(*)(const char *))vs("libnvidia-glvkspirv.so." NVG_NGI_DRIVER_VERSION, "__nvvm_p9Q27wN5qg");
    out->compiler_interface = (int (*)(uint64_t, const uint64_t *, void **))vs("libnvidia-gpucomp.so." NVG_NGI_DRIVER_VERSION, "nvGetCompilerInterface");
    if (!out->glv_lookup || !out->compiler_interface)
        return fail(rt, NVG_E_UNSUPPORTED, "the facade's closure lacks NVIDIA's compiler entry points%s", NULL);
    return NVG_OK;
}

EXPORT nvg_result nvg_runtime_egl(nvg_runtime *rt, nvg_egl_entry *out) {
    if (!rt || !header_ok(out, NVG_STRUCT_EGL_ENTRY, sizeof *out)) return -EINVAL;
    void *(*vs)(const char *, const char *) = (void *(*)(const char *, const char *))dlsym(rt->lib, "nvg_backend_vendor_symbol_v1");
    if (!vs) return fail(rt, NVG_E_UNSUPPORTED, "the facade does not export its vendor symbols%s", NULL);
    out->egl_main = (unsigned int (*)(uint32_t, const void *, void *, void *))vs("libEGL_nvidia.so." NVG_NGI_DRIVER_VERSION, "__egl_Main");
    if (!out->egl_main) return fail(rt, NVG_E_UNSUPPORTED, "the facade's closure lacks libEGL_nvidia's __egl_Main%s", NULL);
    return NVG_OK;
}

EXPORT nvg_result nvg_runtime_surface(nvg_runtime *rt, nvg_surface_entry *out) {
    if (!rt || !header_ok(out, NVG_STRUCT_SURFACE_ENTRY, offsetof(nvg_surface_entry, dirty))) return -EINVAL;
    out->vram_fd = (int (*)(uint32_t, uint32_t, uint64_t))dlsym(rt->lib, "nvg_surface_vram_fd_v1");
    out->vram_close = (int (*)(int))dlsym(rt->lib, "nvg_surface_vram_close_v1");
    out->error = (int (*)(void))dlsym(rt->lib, "nvg_backend_errno_v1");
    out->refresh = (int (*)(uint32_t, uint32_t, uint64_t, uint32_t *, uint32_t *))dlsym(rt->lib, "nvg_surface_refresh_v1");
    if (!out->vram_fd || !out->vram_close || !out->error || !out->refresh)
        return fail(rt, NVG_E_UNSUPPORTED, "the facade does not export the IOSurface entry points%s", NULL);
    if (out->h.size >= sizeof *out) {
        out->dirty = (int (*)(uint32_t, uint32_t, uint32_t, uint32_t *))dlsym(rt->lib, "nvg_surface_dirty_v1");
        if (!out->dirty) return fail(rt, NVG_E_UNSUPPORTED, "the facade does not export the IOSurface entry points%s", NULL);
    }
    return NVG_OK;
}

EXPORT nvg_result nvg_runtime_rebuild(nvg_runtime *rt, nvg_rebuild_entry *out) {
    if (!rt || !header_ok(out, NVG_STRUCT_REBUILD_ENTRY, offsetof(nvg_rebuild_entry, fd_dup))) return -EINVAL;
    out->cpu_rebind = (int (*)(uint64_t, uint64_t, uint64_t))dlsym(rt->lib, "nvg_backend_cpu_rebind_v1");
    out->cpu_unbind = (int (*)(uint64_t, uint64_t))dlsym(rt->lib, "nvg_backend_cpu_unbind_v1");
    if (!out->cpu_rebind || !out->cpu_unbind) return fail(rt, NVG_E_UNSUPPORTED, "the facade does not export the rebuild entry points%s", NULL);
    if (out->h.size >= offsetof(nvg_rebuild_entry, cpu_hold)) {
        out->fd_dup = (int (*)(int))dlsym(rt->lib, "nvg_backend_fd_dup_v1");
        out->fd_close = (int (*)(int))dlsym(rt->lib, "nvg_backend_fd_close_v1");
        if (!out->fd_dup || !out->fd_close) return fail(rt, NVG_E_UNSUPPORTED, "the facade does not export the rebuild entry points%s", NULL);
    }
    if (out->h.size >= sizeof *out) out->cpu_hold = (int (*)(uint64_t, uint64_t, int))dlsym(rt->lib, "nvg_backend_cpu_hold_v1");   /* NULL: an older facade */
    return NVG_OK;
}

EXPORT nvg_result nvg_runtime_identity(nvg_runtime *rt, nvg_identity *out) {
    if (!rt || !header_ok(out, NVG_STRUCT_IDENTITY, sizeof *out)) return -EINVAL;
    uint32_t size = out->h.size;
    memset(out, 0, sizeof *out);
    out->h = (nvg_header){ NVG_STRUCT_IDENTITY, size };
    json_field(rt->identity_json, "manifest_sha256", out->manifest_sha256, sizeof out->manifest_sha256);
    json_field(rt->identity_json, "driver", out->driver_version, sizeof out->driver_version);
    snprintf(out->rmt_adapter, sizeof out->rmt_adapter, "xnvg-v1");
    char pci[16];
    if (json_field(rt->identity_json, "pci", pci, sizeof pci)) sscanf(pci, "%x:%x", &out->pci_vendor, &out->pci_device);
    out->rmt_version = 0;                                                 /* RMT not extracted yet (design 08 M1) */
    out->ngi_version = NVG_API_VERSION;
    if (snprintf(out->json, sizeof out->json, "%s", rt->identity_json) >= (int)sizeof out->json)
        return fail(rt, NVG_E_UNSUPPORTED, "identity JSON longer than nvg_identity.json%s", NULL);
    return NVG_OK;
}

EXPORT nvg_result nvg_runtime_caps(nvg_runtime *rt, nvg_caps *out) {
    if (!rt || !header_ok(out, NVG_STRUCT_CAPS, sizeof *out)) return -EINVAL;
    uint32_t size = out->h.size;
    memset(out, 0, sizeof *out);
    out->h = (nvg_header){ NVG_STRUCT_CAPS, size };
    out->vk_api_version = rt->api_version;
    out->device_extension_count = rt->ext_n;
    out->device_extensions = (const char *const *)rt->ext_names;
    out->device_extension_versions = rt->ext_versions;
    out->binding_abi_min = out->binding_abi_max = NVG_BINDING_ABI_VERSION;
    out->modules_available = 0;   /* module closures are verified by nvg_module_load, which is not in this slice */
    out->rmt_caps = 0;            /* reported by the RMT adapter once it exists; 0 is "none claimed", not measured */
    return NVG_OK;
}
