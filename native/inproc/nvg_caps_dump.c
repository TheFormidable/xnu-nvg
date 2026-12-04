/* SPDX-License-Identifier: Apache-2.0
 *
 * nvg_caps_dump: what NVIDIA's proprietary Vulkan driver offers through the in-process facade, read-only.
 *
 * Opens libnvg_vulkan.dylib, makes a VkInstance, takes the one physical device and prints JSON with the instance and
 * device extensions (with spec versions), the core properties and driver identity, queue families (with video codec
 * operations when the headers know VK_KHR_video_queue), memory types and heaps, and the feature structs of the
 * extensions the NVGMetal design depends on (metal/docs/01-contrato-metal.md §7). No VkDevice is created and nothing is
 * submitted to the GPU: it is the lightest proprietary-driver touch that answers "which extensions and features".
 *
 * Feature structs are printed as the ordered list of their VkBool32 members (the order of vulkan_core.h at
 * "header_version"); a struct is only queried when the device lists its extension (or the core version covers it).
 *
 * Build (macOS):  xcrun clang -std=c11 -O2 -Wall -Wextra -Werror -I<vulkan include> nvg_caps_dump.c -o nvg_caps_dump
 * Run:            ./nvg_caps_dump build/libnvg_vulkan.dylib > caps.json        (exit 0 ok, 2 load/instance failure) */
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef PFN_vkVoidFunction (*PFN_icd_gipa)(VkInstance, const char *);
static PFN_icd_gipa gipa;
static PFN_vkGetPhysicalDeviceFeatures2 get_features2;
static VkPhysicalDevice pd;
static VkExtensionProperties *dev_ext;
static uint32_t dev_ext_n, api_version;

static int has_ext(const char *name) {
    for (uint32_t i = 0; i < dev_ext_n; i++)
        if (!strcmp(dev_ext[i].extensionName, name)) return 1;
    return 0;
}
static void json_str(const char *s) {
    putchar('"');
    for (; *s; s++) {
        if (*s == '"' || *s == '\\') printf("\\%c", *s);
        else if ((unsigned char)*s < 0x20) printf("\\u%04x", (unsigned char)*s);
        else putchar(*s);
    }
    putchar('"');
}
static void hex16(const uint8_t u[16]) { putchar('"'); for (int i = 0; i < 16; i++) printf("%02x", u[i]); putchar('"'); }

/* Query one feature struct alone and print its VkBool32 members, which follow sType and pNext. */
static int first_feature = 1;
static void feature(const char *label, const char *requires_ext, uint32_t min_api, VkStructureType stype, size_t size) {
    int avail = requires_ext ? has_ext(requires_ext) : 1;
    if (min_api && api_version < min_api) avail = avail && requires_ext;   /* core structs need the core version */
    printf("%s\n    ", first_feature ? "" : ","); first_feature = 0;
    json_str(label); printf(": ");
    if (!avail) { printf("null"); return; }
    unsigned char *buf = calloc(1, size);
    VkBaseOutStructure *head = (VkBaseOutStructure *)buf;
    head->sType = stype;
    VkPhysicalDeviceFeatures2 f2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, buf, {0} };
    get_features2(pd, &f2);
    const size_t off = offsetof(VkBaseOutStructure, pNext) + sizeof(void *);
    printf("[");
    for (size_t o = off, k = 0; o + sizeof(VkBool32) <= size; o += sizeof(VkBool32), k++) {
        VkBool32 b; memcpy(&b, buf + o, sizeof b);
        printf("%s%u", k ? "," : "", b);
    }
    printf("]");
    free(buf);
}
#define FEAT(T, STYPE, EXT, API) feature(#T, EXT, API, STYPE, sizeof(T))

int main(int argc, char **argv) {
    const char *lib = argc > 1 ? argv[1] : "build/libnvg_vulkan.dylib";
    void *h = dlopen(lib, RTLD_NOW | RTLD_LOCAL);
    if (!h) { fprintf(stderr, "NVG_CAPS FAIL dlopen %s\n", dlerror()); return 2; }
    VkResult (*neg)(uint32_t *) = (VkResult (*)(uint32_t *))dlsym(h, "vk_icdNegotiateLoaderICDInterfaceVersion");
    gipa = (PFN_icd_gipa)dlsym(h, "vk_icdGetInstanceProcAddr");
    const char *(*identity)(void) = (const char *(*)(void))dlsym(h, "nvg_backend_identity_v1");
    if (!neg || !gipa) { fprintf(stderr, "NVG_CAPS FAIL exports\n"); return 2; }
    uint32_t v = 5;
    if (neg(&v)) { fprintf(stderr, "NVG_CAPS FAIL negotiate\n"); return 2; }

    PFN_vkEnumerateInstanceExtensionProperties ie = (PFN_vkEnumerateInstanceExtensionProperties)gipa(NULL, "vkEnumerateInstanceExtensionProperties");
    PFN_vkCreateInstance ci = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
    if (!ie || !ci) { fprintf(stderr, "NVG_CAPS FAIL global entry points\n"); return 2; }
    uint32_t in = 0; ie(NULL, &in, NULL);
    VkExtensionProperties *iext = calloc(in ? in : 1, sizeof *iext); ie(NULL, &in, iext);

    VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, "nvg_caps_dump", 1, "nvg", 1, VK_API_VERSION_1_3 };
    VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &app, 0, NULL, 0, NULL };
    VkInstance inst;
    VkResult r = ci(&ici, NULL, &inst);
    if (r) { fprintf(stderr, "NVG_CAPS FAIL vkCreateInstance %d\n", r); return 2; }
#define I(name) PFN_##name name = (PFN_##name)gipa(inst, #name); if (!name) { fprintf(stderr, "NVG_CAPS FAIL missing %s\n", #name); return 2; }
    I(vkEnumeratePhysicalDevices) I(vkGetPhysicalDeviceProperties2) I(vkEnumerateDeviceExtensionProperties)
    I(vkGetPhysicalDeviceMemoryProperties) I(vkGetPhysicalDeviceQueueFamilyProperties2) I(vkGetPhysicalDeviceFeatures2)
    I(vkDestroyInstance)
    get_features2 = vkGetPhysicalDeviceFeatures2;
    uint32_t n = 0; vkEnumeratePhysicalDevices(inst, &n, NULL);
    if (n != 1) { fprintf(stderr, "NVG_CAPS FAIL %u physical devices (expected 1)\n", n); vkDestroyInstance(inst, NULL); return 2; }
    vkEnumeratePhysicalDevices(inst, &n, &pd);

    VkPhysicalDeviceDriverProperties drv = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES, NULL, 0, "", "", {0} };
    VkPhysicalDeviceProperties2 p2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &drv, {0} };
    vkGetPhysicalDeviceProperties2(pd, &p2);
    api_version = p2.properties.apiVersion;
    vkEnumerateDeviceExtensionProperties(pd, NULL, &dev_ext_n, NULL);
    dev_ext = calloc(dev_ext_n ? dev_ext_n : 1, sizeof *dev_ext);
    vkEnumerateDeviceExtensionProperties(pd, NULL, &dev_ext_n, dev_ext);

    printf("{\n  \"tool\": \"nvg_caps_dump\", \"header_version\": %u, \"read_only\": true, \"device_created\": false,\n", VK_HEADER_VERSION);
    printf("  \"identity\": %s,\n", identity ? identity() : "null");
    const VkPhysicalDeviceProperties *p = &p2.properties;
    printf("  \"device\": {\"name\": "); json_str(p->deviceName);
    printf(", \"vendor\": %u, \"device_id\": %u, \"api\": \"%u.%u.%u\", \"driver_version\": %u, \"driver_id\": %u, \"driver_name\": ",
           p->vendorID, p->deviceID, VK_API_VERSION_MAJOR(api_version), VK_API_VERSION_MINOR(api_version),
           VK_API_VERSION_PATCH(api_version), p->driverVersion, drv.driverID);
    json_str(drv.driverName); printf(", \"driver_info\": "); json_str(drv.driverInfo);
    printf(", \"pipeline_cache_uuid\": "); hex16(p->pipelineCacheUUID); printf("},\n");

    printf("  \"instance_extensions\": {");
    for (uint32_t i = 0; i < in; i++) { printf("%s", i ? ", " : ""); json_str(iext[i].extensionName); printf(": %u", iext[i].specVersion); }
    printf("},\n  \"device_extensions\": {");
    for (uint32_t i = 0; i < dev_ext_n; i++) { printf("%s\n    ", i ? "," : ""); json_str(dev_ext[i].extensionName); printf(": %u", dev_ext[i].specVersion); }
    printf("\n  },\n");

    uint32_t qn = 0; vkGetPhysicalDeviceQueueFamilyProperties2(pd, &qn, NULL);
    VkQueueFamilyProperties2 *qf = calloc(qn ? qn : 1, sizeof *qf);
#ifdef VK_KHR_video_queue
    VkQueueFamilyVideoPropertiesKHR *qv = calloc(qn ? qn : 1, sizeof *qv);
    int video = has_ext("VK_KHR_video_queue");
#endif
    for (uint32_t i = 0; i < qn; i++) {
        qf[i].sType = VK_STRUCTURE_TYPE_QUEUE_FAMILY_PROPERTIES_2;
#ifdef VK_KHR_video_queue
        if (video) { qv[i].sType = VK_STRUCTURE_TYPE_QUEUE_FAMILY_VIDEO_PROPERTIES_KHR; qf[i].pNext = &qv[i]; }
#endif
    }
    vkGetPhysicalDeviceQueueFamilyProperties2(pd, &qn, qf);
    printf("  \"queue_families\": [");
    for (uint32_t i = 0; i < qn; i++) {
        const VkQueueFamilyProperties *q = &qf[i].queueFamilyProperties;
        printf("%s\n    {\"flags\": %u, \"count\": %u, \"timestamp_bits\": %u", i ? "," : "", q->queueFlags, q->queueCount, q->timestampValidBits);
#ifdef VK_KHR_video_queue
        if (video) printf(", \"video_codec_operations\": %u", qv[i].videoCodecOperations);
#endif
        printf("}");
    }
    printf("\n  ],\n");

    VkPhysicalDeviceMemoryProperties mp; vkGetPhysicalDeviceMemoryProperties(pd, &mp);
    printf("  \"memory_heaps\": [");
    for (uint32_t i = 0; i < mp.memoryHeapCount; i++)
        printf("%s{\"size\": %llu, \"flags\": %u}", i ? ", " : "", (unsigned long long)mp.memoryHeaps[i].size, mp.memoryHeaps[i].flags);
    printf("],\n  \"memory_types\": [");
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
        printf("%s{\"heap\": %u, \"flags\": %u}", i ? ", " : "", mp.memoryTypes[i].heapIndex, mp.memoryTypes[i].propertyFlags);
    printf("],\n  \"features\": {");

    FEAT(VkPhysicalDeviceVulkan11Features, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, NULL, VK_API_VERSION_1_2);
    FEAT(VkPhysicalDeviceVulkan12Features, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, NULL, VK_API_VERSION_1_2);
    FEAT(VkPhysicalDeviceVulkan13Features, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, NULL, VK_API_VERSION_1_3);
#ifdef VK_API_VERSION_1_4
    FEAT(VkPhysicalDeviceVulkan14Features, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_4_FEATURES, NULL, VK_API_VERSION_1_4);
#endif
#ifdef VK_EXT_descriptor_buffer
    FEAT(VkPhysicalDeviceDescriptorBufferFeaturesEXT, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_BUFFER_FEATURES_EXT, "VK_EXT_descriptor_buffer", 0);
#endif
#ifdef VK_EXT_descriptor_heap
    FEAT(VkPhysicalDeviceDescriptorHeapFeaturesEXT, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_HEAP_FEATURES_EXT, "VK_EXT_descriptor_heap", 0);
#endif
#ifdef VK_EXT_mutable_descriptor_type
    FEAT(VkPhysicalDeviceMutableDescriptorTypeFeaturesEXT, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MUTABLE_DESCRIPTOR_TYPE_FEATURES_EXT, "VK_EXT_mutable_descriptor_type", 0);
#endif
#ifdef VK_EXT_shader_object
    FEAT(VkPhysicalDeviceShaderObjectFeaturesEXT, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_OBJECT_FEATURES_EXT, "VK_EXT_shader_object", 0);
#endif
#ifdef VK_KHR_pipeline_binary
    FEAT(VkPhysicalDevicePipelineBinaryFeaturesKHR, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_BINARY_FEATURES_KHR, "VK_KHR_pipeline_binary", 0);
#endif
#ifdef VK_EXT_mesh_shader
    FEAT(VkPhysicalDeviceMeshShaderFeaturesEXT, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT, "VK_EXT_mesh_shader", 0);
#endif
#ifdef VK_KHR_robustness2
    FEAT(VkPhysicalDeviceRobustness2FeaturesKHR, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_KHR, "VK_KHR_robustness2", 0);
#endif
#ifdef VK_EXT_robustness2
    FEAT(VkPhysicalDeviceRobustness2FeaturesEXT, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT, "VK_EXT_robustness2", 0);
#endif
#ifdef VK_EXT_device_generated_commands
    FEAT(VkPhysicalDeviceDeviceGeneratedCommandsFeaturesEXT, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEVICE_GENERATED_COMMANDS_FEATURES_EXT, "VK_EXT_device_generated_commands", 0);
#endif
#ifdef VK_EXT_pageable_device_local_memory
    FEAT(VkPhysicalDevicePageableDeviceLocalMemoryFeaturesEXT, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PAGEABLE_DEVICE_LOCAL_MEMORY_FEATURES_EXT, "VK_EXT_pageable_device_local_memory", 0);
#endif
#ifdef VK_KHR_cooperative_matrix
    FEAT(VkPhysicalDeviceCooperativeMatrixFeaturesKHR, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COOPERATIVE_MATRIX_FEATURES_KHR, "VK_KHR_cooperative_matrix", 0);
#endif
#ifdef VK_KHR_fragment_shader_barycentric
    FEAT(VkPhysicalDeviceFragmentShaderBarycentricFeaturesKHR, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADER_BARYCENTRIC_FEATURES_KHR, "VK_KHR_fragment_shader_barycentric", 0);
#endif
#ifdef VK_EXT_fragment_shader_interlock
    FEAT(VkPhysicalDeviceFragmentShaderInterlockFeaturesEXT, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADER_INTERLOCK_FEATURES_EXT, "VK_EXT_fragment_shader_interlock", 0);
#endif
#ifdef VK_EXT_extended_dynamic_state3
    FEAT(VkPhysicalDeviceExtendedDynamicState3FeaturesEXT, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_FEATURES_EXT, "VK_EXT_extended_dynamic_state3", 0);
#endif
#ifdef VK_KHR_acceleration_structure
    FEAT(VkPhysicalDeviceAccelerationStructureFeaturesKHR, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR, "VK_KHR_acceleration_structure", 0);
#endif
#ifdef VK_KHR_ray_query
    FEAT(VkPhysicalDeviceRayQueryFeaturesKHR, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR, "VK_KHR_ray_query", 0);
#endif
    printf("\n  }\n}\n");
    vkDestroyInstance(inst, NULL);
    free(dev_ext); free(iext); free(qf);
#ifdef VK_KHR_video_queue
    free(qv);
#endif
    return 0;
}
