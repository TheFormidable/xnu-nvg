/* SPDX-License-Identifier: Apache-2.0 */
#include "nvg_gl_loader.h"
#include <pthread.h>
#include <stdio.h>
#include <string.h>

typedef struct { int32_t type; int32_t pad; const void *next; uint32_t flags; int32_t pad2; const void *app_info;
                 uint32_t layer_count; int32_t pad3; const char *const *layers; uint32_t ext_count; int32_t pad4;
                 const char *const *exts; } nvgvk_instance_create_info;
_Static_assert(sizeof(void *) == 8, "LP64 only (macOS x86_64 / arm64)");
_Static_assert(offsetof(nvgvk_instance_create_info, layer_count) == 32 && offsetof(nvgvk_instance_create_info, exts) == 56 &&
               sizeof(nvgvk_instance_create_info) == 64, "VkInstanceCreateInfo layout");

#define VK_SUCCESS 0
#define VK_ERROR_INITIALIZATION_FAILED (-3)
#define VK_ERROR_LAYER_NOT_PRESENT (-6)
#define VK_API_VERSION_1_0 0x00400000u

typedef int32_t (*pfn_create)(const void *, const void *, void **);
typedef int32_t (*pfn_enum_ext)(const char *, uint32_t *, void *);
typedef int32_t (*pfn_version)(uint32_t *);

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static nvg_gl_provider g_provider;
static int g_state;                       /* 0 not tried, 1 ready, -1 failed (sticky: no retry storms, no fallback) */
static nvg_gl_icd g_icd;
static pfn_create g_create;
static pfn_enum_ext g_enum_ext;
static pfn_version g_version;
static char g_why[256];
typedef void *(*pfn_gdpa)(void *, const char *);
static pfn_gdpa g_gdpa;                    /* the driver's, taken from the first instance that offers it */

void nvg_gl_loader_set_provider(nvg_gl_provider p) {
    pthread_mutex_lock(&g_lock);
    g_provider = p;
    pthread_mutex_unlock(&g_lock);
}

void nvg_gl_loader_reset_for_test(void) {
    pthread_mutex_lock(&g_lock);
    g_state = 0; g_why[0] = 0; g_create = 0; g_enum_ext = 0; g_version = 0; g_icd.get_instance_proc_addr = 0;
    __atomic_store_n(&g_gdpa, (pfn_gdpa)0, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&g_lock);
}

const char *nvg_gl_loader_error(void) { return g_state < 0 ? g_why : ""; }

static int ready(void) {
    pthread_mutex_lock(&g_lock);
    if (g_state == 0) {
        g_state = -1;
        if (!g_provider) {
            snprintf(g_why, sizeof g_why, "no NGI runtime provider is set");
        } else if (g_provider(&g_icd, g_why, sizeof g_why) != 0 || !g_icd.get_instance_proc_addr) {
            if (!g_why[0]) snprintf(g_why, sizeof g_why, "the NGI runtime did not open");
            g_icd.get_instance_proc_addr = 0;
        } else {
            g_create = (pfn_create)g_icd.get_instance_proc_addr(0, "vkCreateInstance");
            g_enum_ext = (pfn_enum_ext)g_icd.get_instance_proc_addr(0, "vkEnumerateInstanceExtensionProperties");
            g_version = (pfn_version)g_icd.get_instance_proc_addr(0, "vkEnumerateInstanceVersion"); /* optional */
            if (g_create && g_enum_ext) { g_state = 1; g_why[0] = 0; }
            else snprintf(g_why, sizeof g_why, "the driver lacks a global entry point (%s)", g_create ? "vkEnumerateInstanceExtensionProperties" : "vkCreateInstance");
        }
    }
    int ok = g_state == 1;
    static int said;                  /* Zink only reports a VkResult: say why, once */
    if (!ok && !said) { said = 1; fprintf(stderr, "NVGGL: %s\n", g_why); }
    pthread_mutex_unlock(&g_lock);
    return ok;
}

int32_t vkEnumerateInstanceVersion(uint32_t *version) {
    if (!version) return VK_ERROR_INITIALIZATION_FAILED;
    if (!ready()) return VK_ERROR_INITIALIZATION_FAILED;
    if (!g_version) { *version = VK_API_VERSION_1_0; return VK_SUCCESS; }  /* a Vulkan 1.0 ICD, as the loader reports it */
    return g_version(version);
}

int32_t vkEnumerateInstanceExtensionProperties(const char *layer, uint32_t *count, void *props) {
    if (layer) return VK_ERROR_LAYER_NOT_PRESENT;                     /* there are no layers */
    if (!ready()) return VK_ERROR_INITIALIZATION_FAILED;
    return g_enum_ext(NULL, count, props);
}

int32_t vkEnumerateInstanceLayerProperties(uint32_t *count, void *props) {
    (void)props;
    if (!count) return VK_ERROR_INITIALIZATION_FAILED;
    *count = 0;
    return VK_SUCCESS;
}

int32_t vkCreateInstance(const void *create_info, const void *allocator, void **instance) {
    if (!create_info || !instance) return VK_ERROR_INITIALIZATION_FAILED;
    if (((const nvgvk_instance_create_info *)create_info)->layer_count) return VK_ERROR_LAYER_NOT_PRESENT;
    if (!ready()) return VK_ERROR_INITIALIZATION_FAILED;
    int32_t r = g_create(create_info, allocator, instance);
    if (r == VK_SUCCESS && !__atomic_load_n(&g_gdpa, __ATOMIC_ACQUIRE))
        __atomic_store_n(&g_gdpa, (pfn_gdpa)g_icd.get_instance_proc_addr((uint64_t)(uintptr_t)*instance, "vkGetDeviceProcAddr"),
                         __ATOMIC_RELEASE);
    return r;
}

/* Zink resolves this one by symbol, next to vkGetInstanceProcAddr, before it has any instance. */
void *vkGetDeviceProcAddr(void *device, const char *name) {
    pfn_gdpa gdpa = __atomic_load_n(&g_gdpa, __ATOMIC_ACQUIRE);
    return device && name && gdpa ? gdpa(device, name) : NULL;
}

void *vkGetInstanceProcAddr(void *instance, const char *name) {
    if (!name) return NULL;
    if (!instance) {                                                  /* the global commands: ours, never the driver's raw */
        if (!strcmp(name, "vkGetInstanceProcAddr")) return (void *)vkGetInstanceProcAddr;
        if (!strcmp(name, "vkCreateInstance")) return (void *)vkCreateInstance;
        if (!strcmp(name, "vkEnumerateInstanceExtensionProperties")) return (void *)vkEnumerateInstanceExtensionProperties;
        if (!strcmp(name, "vkEnumerateInstanceLayerProperties")) return (void *)vkEnumerateInstanceLayerProperties;
        if (!strcmp(name, "vkEnumerateInstanceVersion")) return (void *)vkEnumerateInstanceVersion;
        return NULL;
    }
    if (!ready()) return NULL;
    return g_icd.get_instance_proc_addr((uint64_t)(uintptr_t)instance, name);
}
