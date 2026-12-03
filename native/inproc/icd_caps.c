/* Capabilities of NVIDIA's proprietary Vulkan ICD as libnvg_vulkan.dylib exposes it, for the independence design
 * (group E): one JSON document with the instance version and extensions, the device properties and limits, every
 * device extension with its spec version, the core features, every Features/Properties structure of the Vulkan
 * header that the device's version or extensions provide, queue families, memory heaps and types, and the format
 * properties of every VkFormat of the header.
 *
 * Read-only: no device is created, nothing is submitted, no memory is allocated on the GPU. A structure is chained
 * only when the device reports its Vulkan version or advertises its extension (chaining anything else is invalid
 * usage). The tables come from gen_icd_caps.py run on the header this file is compiled against.
 *
 * usage: icd_caps [libnvg_vulkan.dylib] > caps.json */
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "icd_caps_tables.h"

typedef PFN_vkVoidFunction (*PFN_icd_gipa)(VkInstance, const char *);

static void jstr(const char *s) {
    putchar('"');
    for (; *s; s++) { if (*s == '"' || *s == '\\') putchar('\\'); putchar(*s); }
    putchar('"');
}

int main(int argc, char **argv) {
    const char *lib = argc > 1 ? argv[1] : "build/libnvg_vulkan.dylib";
    void *h = dlopen(lib, RTLD_NOW | RTLD_LOCAL);
    if (!h) { fprintf(stderr, "icd_caps: dlopen %s\n", dlerror()); return 2; }
    VkResult (*neg)(uint32_t *) = (VkResult (*)(uint32_t *))dlsym(h, "vk_icdNegotiateLoaderICDInterfaceVersion");
    PFN_icd_gipa gipa = (PFN_icd_gipa)dlsym(h, "vk_icdGetInstanceProcAddr");
    const char *(*identity)(void) = (const char *(*)(void))dlsym(h, "nvg_backend_identity_v1");
    if (!neg || !gipa) { fprintf(stderr, "icd_caps: not an ICD (exports)\n"); return 2; }
    uint32_t v = 5; VkResult r = neg(&v);
    if (r) { fprintf(stderr, "icd_caps: negotiate %d\n", r); return 2; }
    PFN_vkEnumerateInstanceVersion eiv = (PFN_vkEnumerateInstanceVersion)gipa(NULL, "vkEnumerateInstanceVersion");
    PFN_vkEnumerateInstanceExtensionProperties eie = (PFN_vkEnumerateInstanceExtensionProperties)gipa(NULL, "vkEnumerateInstanceExtensionProperties");
    PFN_vkCreateInstance ci = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
    uint32_t iver = VK_API_VERSION_1_0; if (eiv) eiv(&iver);
    printf("{\"tool\":\"icd_caps\",\"header\":%u,\"icd_interface\":%u,\"identity\":", VK_HEADER_VERSION, v);
    const char *id = identity ? identity() : NULL;
    if (id && *id == '{') printf("%s", id); else if (id) jstr(id); else printf("null");
    printf(",\"instance_version\":\"%u.%u.%u\",\"instance_extensions\":{", VK_API_VERSION_MAJOR(iver), VK_API_VERSION_MINOR(iver), VK_API_VERSION_PATCH(iver));
    uint32_t n = 0; if (eie) eie(NULL, &n, NULL);
    VkExtensionProperties *ie = calloc(n ? n : 1, sizeof *ie); if (eie) eie(NULL, &n, ie);
    for (uint32_t i = 0; i < n; i++) { if (i) putchar(','); jstr(ie[i].extensionName); printf(":%u", ie[i].specVersion); }
    printf("}");
    /* the instance asks for the device's own version below; 1.3 is what MetalTest's path uses today */
    VkApplicationInfo ai = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, "xnu-nvg-icd-caps", 1, "xnu-nvg", 1, iver };
    VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &ai, 0, NULL, 0, NULL };
    VkInstance inst = VK_NULL_HANDLE;
    if (!ci || (r = ci(&ici, NULL, &inst)) || !inst) { printf("}\n"); fprintf(stderr, "icd_caps: vkCreateInstance %d\n", r); return 2; }
#define I(name) PFN_##name name = (PFN_##name)gipa(inst, #name); if (!name) { printf("}\n"); fprintf(stderr, "icd_caps: missing %s\n", #name); return 2; }
    I(vkEnumeratePhysicalDevices) I(vkGetPhysicalDeviceProperties2) I(vkGetPhysicalDeviceFeatures2)
    I(vkGetPhysicalDeviceQueueFamilyProperties) I(vkGetPhysicalDeviceMemoryProperties) I(vkEnumerateDeviceExtensionProperties)
    I(vkGetPhysicalDeviceFormatProperties) I(vkDestroyInstance)
    g_vkGetPhysicalDeviceFeatures2 = vkGetPhysicalDeviceFeatures2; g_vkGetPhysicalDeviceProperties2 = vkGetPhysicalDeviceProperties2;
    uint32_t np = 0; vkEnumeratePhysicalDevices(inst, &np, NULL);
    VkPhysicalDevice pds[8]; if (np > 8) np = 8; vkEnumeratePhysicalDevices(inst, &np, pds);
    printf(",\"devices\":[");
    for (uint32_t d = 0; d < np; d++) {
        VkPhysicalDevice pd = pds[d];
        VkPhysicalDeviceProperties2 p2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 };
        vkGetPhysicalDeviceProperties2(pd, &p2);
        const VkPhysicalDeviceProperties *p = &p2.properties;
        printf("%s{\"name\":", d ? "," : ""); jstr(p->deviceName);
        printf(",\"vendor\":%u,\"device\":%u,\"type\":%d,\"api\":\"%u.%u.%u\",\"driver_version\":%u,\"pipeline_cache_uuid\":\"",
               p->vendorID, p->deviceID, p->deviceType, VK_API_VERSION_MAJOR(p->apiVersion), VK_API_VERSION_MINOR(p->apiVersion),
               VK_API_VERSION_PATCH(p->apiVersion), p->driverVersion);
        for (int k = 0; k < 16; k++) printf("%02x", p->pipelineCacheUUID[k]);
        printf("\",\"limits\":"); dump_VkPhysicalDeviceLimits(&p->limits);
        printf(",\"sparse\":"); dump_VkPhysicalDeviceSparseProperties(&p->sparseProperties);
        VkPhysicalDeviceFeatures2 f2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
        vkGetPhysicalDeviceFeatures2(pd, &f2);
        printf(",\"features\":"); dump_VkPhysicalDeviceFeatures(&f2.features);
        uint32_t ne = 0; vkEnumerateDeviceExtensionProperties(pd, NULL, &ne, NULL);
        VkExtensionProperties *ex = calloc(ne ? ne : 1, sizeof *ex); vkEnumerateDeviceExtensionProperties(pd, NULL, &ne, ex);
        printf(",\"extensions\":{");
        for (uint32_t i = 0; i < ne; i++) { if (i) putchar(','); jstr(ex[i].extensionName); printf(":%u", ex[i].specVersion); }
        printf("},\"structures\":{");
        int first = 1;
        for (const struct caps_struct *c = caps_structs; c->name; c++) {
            int have = c->version ? p->apiVersion >= c->version : 0;
            for (uint32_t i = 0; !have && c->extension && i < ne; i++) have = !strcmp(ex[i].extensionName, c->extension);
            if (!have) continue;
            printf("%s\"%s\":", first ? "" : ",", c->name); first = 0;
            c->query(pd);
        }
        printf("},\"queue_families\":[");
        uint32_t nq = 0; vkGetPhysicalDeviceQueueFamilyProperties(pd, &nq, NULL);
        VkQueueFamilyProperties *qf = calloc(nq ? nq : 1, sizeof *qf); vkGetPhysicalDeviceQueueFamilyProperties(pd, &nq, qf);
        for (uint32_t i = 0; i < nq; i++)
            printf("%s{\"flags\":%u,\"count\":%u,\"timestamp_bits\":%u,\"granularity\":[%u,%u,%u]}", i ? "," : "", qf[i].queueFlags, qf[i].queueCount,
                   qf[i].timestampValidBits, qf[i].minImageTransferGranularity.width, qf[i].minImageTransferGranularity.height,
                   qf[i].minImageTransferGranularity.depth);
        VkPhysicalDeviceMemoryProperties mp; vkGetPhysicalDeviceMemoryProperties(pd, &mp);
        printf("],\"memory_heaps\":[");
        for (uint32_t i = 0; i < mp.memoryHeapCount; i++) printf("%s{\"size\":%llu,\"flags\":%u}", i ? "," : "", (unsigned long long)mp.memoryHeaps[i].size, mp.memoryHeaps[i].flags);
        printf("],\"memory_types\":[");
        for (uint32_t i = 0; i < mp.memoryTypeCount; i++) printf("%s{\"heap\":%u,\"flags\":%u}", i ? "," : "", mp.memoryTypes[i].heapIndex, mp.memoryTypes[i].propertyFlags);
        printf("],\"formats\":{");
        first = 1;
        for (unsigned i = 0; caps_formats[i].name; i++) {
            VkFormat f = caps_formats[i].value;
            if (f == VK_FORMAT_UNDEFINED) continue;
            /* formats of extensions (>= 1000000000) are queried only where a core version the device reports has them */
            if ((unsigned)f >= 1000000000u) {
                /* only the ranges a core version promoted, by that version */
                unsigned ok = p->apiVersion >= VK_API_VERSION_1_1 && (unsigned)f >= 1000156000u && (unsigned)f < 1000157000u;   /* YCbCr (1.1) */
                ok |= p->apiVersion >= VK_API_VERSION_1_3 && (((unsigned)f >= 1000066000u && (unsigned)f < 1000067000u) ||   /* ASTC HDR (1.3) */
                       ((unsigned)f >= 1000330000u && (unsigned)f < 1000331000u) || ((unsigned)f >= 1000340000u && (unsigned)f < 1000341000u));
                ok |= p->apiVersion >= VK_MAKE_API_VERSION(0, 1, 4, 0) && (unsigned)f >= 1000470000u && (unsigned)f < 1000471000u;
                if (!ok) continue;
            }
            VkFormatProperties fp; vkGetPhysicalDeviceFormatProperties(pd, f, &fp);
            if (!fp.linearTilingFeatures && !fp.optimalTilingFeatures && !fp.bufferFeatures) continue;
            printf("%s\"%s\":[%u,%u,%u]", first ? "" : ",", caps_formats[i].name, fp.linearTilingFeatures, fp.optimalTilingFeatures, fp.bufferFeatures);
            first = 0;
        }
        printf("}}");
        free(ex); free(qf);
    }
    printf("]}\n");
    vkDestroyInstance(inst, NULL);
    return 0;
}
