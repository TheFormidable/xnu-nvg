/* SPDX-License-Identifier: GPL-3.0-only
 *
 * nvg_caps_dump: what NVIDIA's proprietary Vulkan driver offers through the in-process facade, read-only.
 *
 * Opens libnvg_vulkan.dylib, makes a VkInstance, takes the one physical device and prints JSON with the instance and
 * device extensions (with spec versions), the core properties and driver identity, queue families (with video codec
 * operations when the headers know VK_KHR_video_queue), memory types and heaps, every VkPhysicalDeviceLimits member and
 * the subgroup properties (GL0b), and the feature structs of the
 * extensions the NVGMetal design depends on (2508c38b:docs/historico/diseno/01-contrato-metal.md §7). No VkDevice is created and nothing is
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

    VkPhysicalDeviceVulkan11Properties v11 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_PROPERTIES, NULL, {0}, {0}, {0}, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    VkPhysicalDeviceDriverProperties drv = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES, &v11, 0, "", "", {0} };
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

    /* GL0b (gl/docs/00-diseno-gl-zink.md): every VkPhysicalDeviceLimits member, in vulkan_core.h's order, and the
     * subgroup properties of VkPhysicalDeviceVulkan11Properties, for the GL claims Zink can make. */
    const VkPhysicalDeviceLimits *L = &p->limits;
    int k = 0;
    printf("  \"limits\": {");
    printf("%s\"maxImageDimension1D\": %u", k++ ? ", " : "", (unsigned)L->maxImageDimension1D);
    printf("%s\"maxImageDimension2D\": %u", k++ ? ", " : "", (unsigned)L->maxImageDimension2D);
    printf("%s\"maxImageDimension3D\": %u", k++ ? ", " : "", (unsigned)L->maxImageDimension3D);
    printf("%s\"maxImageDimensionCube\": %u", k++ ? ", " : "", (unsigned)L->maxImageDimensionCube);
    printf("%s\"maxImageArrayLayers\": %u", k++ ? ", " : "", (unsigned)L->maxImageArrayLayers);
    printf("%s\"maxTexelBufferElements\": %u", k++ ? ", " : "", (unsigned)L->maxTexelBufferElements);
    printf("%s\"maxUniformBufferRange\": %u", k++ ? ", " : "", (unsigned)L->maxUniformBufferRange);
    printf("%s\"maxStorageBufferRange\": %u", k++ ? ", " : "", (unsigned)L->maxStorageBufferRange);
    printf("%s\"maxPushConstantsSize\": %u", k++ ? ", " : "", (unsigned)L->maxPushConstantsSize);
    printf("%s\"maxMemoryAllocationCount\": %u", k++ ? ", " : "", (unsigned)L->maxMemoryAllocationCount);
    printf("%s\"maxSamplerAllocationCount\": %u", k++ ? ", " : "", (unsigned)L->maxSamplerAllocationCount);
    printf("%s\"bufferImageGranularity\": %llu", k++ ? ", " : "", (unsigned long long)L->bufferImageGranularity);
    printf("%s\"sparseAddressSpaceSize\": %llu", k++ ? ", " : "", (unsigned long long)L->sparseAddressSpaceSize);
    printf("%s\"maxBoundDescriptorSets\": %u", k++ ? ", " : "", (unsigned)L->maxBoundDescriptorSets);
    printf("%s\"maxPerStageDescriptorSamplers\": %u", k++ ? ", " : "", (unsigned)L->maxPerStageDescriptorSamplers);
    printf("%s\"maxPerStageDescriptorUniformBuffers\": %u", k++ ? ", " : "", (unsigned)L->maxPerStageDescriptorUniformBuffers);
    printf("%s\"maxPerStageDescriptorStorageBuffers\": %u", k++ ? ", " : "", (unsigned)L->maxPerStageDescriptorStorageBuffers);
    printf("%s\"maxPerStageDescriptorSampledImages\": %u", k++ ? ", " : "", (unsigned)L->maxPerStageDescriptorSampledImages);
    printf("%s\"maxPerStageDescriptorStorageImages\": %u", k++ ? ", " : "", (unsigned)L->maxPerStageDescriptorStorageImages);
    printf("%s\"maxPerStageDescriptorInputAttachments\": %u", k++ ? ", " : "", (unsigned)L->maxPerStageDescriptorInputAttachments);
    printf("%s\"maxPerStageResources\": %u", k++ ? ", " : "", (unsigned)L->maxPerStageResources);
    printf("%s\"maxDescriptorSetSamplers\": %u", k++ ? ", " : "", (unsigned)L->maxDescriptorSetSamplers);
    printf("%s\"maxDescriptorSetUniformBuffers\": %u", k++ ? ", " : "", (unsigned)L->maxDescriptorSetUniformBuffers);
    printf("%s\"maxDescriptorSetUniformBuffersDynamic\": %u", k++ ? ", " : "", (unsigned)L->maxDescriptorSetUniformBuffersDynamic);
    printf("%s\"maxDescriptorSetStorageBuffers\": %u", k++ ? ", " : "", (unsigned)L->maxDescriptorSetStorageBuffers);
    printf("%s\"maxDescriptorSetStorageBuffersDynamic\": %u", k++ ? ", " : "", (unsigned)L->maxDescriptorSetStorageBuffersDynamic);
    printf("%s\"maxDescriptorSetSampledImages\": %u", k++ ? ", " : "", (unsigned)L->maxDescriptorSetSampledImages);
    printf("%s\"maxDescriptorSetStorageImages\": %u", k++ ? ", " : "", (unsigned)L->maxDescriptorSetStorageImages);
    printf("%s\"maxDescriptorSetInputAttachments\": %u", k++ ? ", " : "", (unsigned)L->maxDescriptorSetInputAttachments);
    printf("%s\"maxVertexInputAttributes\": %u", k++ ? ", " : "", (unsigned)L->maxVertexInputAttributes);
    printf("%s\"maxVertexInputBindings\": %u", k++ ? ", " : "", (unsigned)L->maxVertexInputBindings);
    printf("%s\"maxVertexInputAttributeOffset\": %u", k++ ? ", " : "", (unsigned)L->maxVertexInputAttributeOffset);
    printf("%s\"maxVertexInputBindingStride\": %u", k++ ? ", " : "", (unsigned)L->maxVertexInputBindingStride);
    printf("%s\"maxVertexOutputComponents\": %u", k++ ? ", " : "", (unsigned)L->maxVertexOutputComponents);
    printf("%s\"maxTessellationGenerationLevel\": %u", k++ ? ", " : "", (unsigned)L->maxTessellationGenerationLevel);
    printf("%s\"maxTessellationPatchSize\": %u", k++ ? ", " : "", (unsigned)L->maxTessellationPatchSize);
    printf("%s\"maxTessellationControlPerVertexInputComponents\": %u", k++ ? ", " : "", (unsigned)L->maxTessellationControlPerVertexInputComponents);
    printf("%s\"maxTessellationControlPerVertexOutputComponents\": %u", k++ ? ", " : "", (unsigned)L->maxTessellationControlPerVertexOutputComponents);
    printf("%s\"maxTessellationControlPerPatchOutputComponents\": %u", k++ ? ", " : "", (unsigned)L->maxTessellationControlPerPatchOutputComponents);
    printf("%s\"maxTessellationControlTotalOutputComponents\": %u", k++ ? ", " : "", (unsigned)L->maxTessellationControlTotalOutputComponents);
    printf("%s\"maxTessellationEvaluationInputComponents\": %u", k++ ? ", " : "", (unsigned)L->maxTessellationEvaluationInputComponents);
    printf("%s\"maxTessellationEvaluationOutputComponents\": %u", k++ ? ", " : "", (unsigned)L->maxTessellationEvaluationOutputComponents);
    printf("%s\"maxGeometryShaderInvocations\": %u", k++ ? ", " : "", (unsigned)L->maxGeometryShaderInvocations);
    printf("%s\"maxGeometryInputComponents\": %u", k++ ? ", " : "", (unsigned)L->maxGeometryInputComponents);
    printf("%s\"maxGeometryOutputComponents\": %u", k++ ? ", " : "", (unsigned)L->maxGeometryOutputComponents);
    printf("%s\"maxGeometryOutputVertices\": %u", k++ ? ", " : "", (unsigned)L->maxGeometryOutputVertices);
    printf("%s\"maxGeometryTotalOutputComponents\": %u", k++ ? ", " : "", (unsigned)L->maxGeometryTotalOutputComponents);
    printf("%s\"maxFragmentInputComponents\": %u", k++ ? ", " : "", (unsigned)L->maxFragmentInputComponents);
    printf("%s\"maxFragmentOutputAttachments\": %u", k++ ? ", " : "", (unsigned)L->maxFragmentOutputAttachments);
    printf("%s\"maxFragmentDualSrcAttachments\": %u", k++ ? ", " : "", (unsigned)L->maxFragmentDualSrcAttachments);
    printf("%s\"maxFragmentCombinedOutputResources\": %u", k++ ? ", " : "", (unsigned)L->maxFragmentCombinedOutputResources);
    printf("%s\"maxComputeSharedMemorySize\": %u", k++ ? ", " : "", (unsigned)L->maxComputeSharedMemorySize);
    printf("%s\"maxComputeWorkGroupCount\": [%u,%u,%u]", k++ ? ", " : "", (unsigned)L->maxComputeWorkGroupCount[0], (unsigned)L->maxComputeWorkGroupCount[1], (unsigned)L->maxComputeWorkGroupCount[2]);
    printf("%s\"maxComputeWorkGroupInvocations\": %u", k++ ? ", " : "", (unsigned)L->maxComputeWorkGroupInvocations);
    printf("%s\"maxComputeWorkGroupSize\": [%u,%u,%u]", k++ ? ", " : "", (unsigned)L->maxComputeWorkGroupSize[0], (unsigned)L->maxComputeWorkGroupSize[1], (unsigned)L->maxComputeWorkGroupSize[2]);
    printf("%s\"subPixelPrecisionBits\": %u", k++ ? ", " : "", (unsigned)L->subPixelPrecisionBits);
    printf("%s\"subTexelPrecisionBits\": %u", k++ ? ", " : "", (unsigned)L->subTexelPrecisionBits);
    printf("%s\"mipmapPrecisionBits\": %u", k++ ? ", " : "", (unsigned)L->mipmapPrecisionBits);
    printf("%s\"maxDrawIndexedIndexValue\": %u", k++ ? ", " : "", (unsigned)L->maxDrawIndexedIndexValue);
    printf("%s\"maxDrawIndirectCount\": %u", k++ ? ", " : "", (unsigned)L->maxDrawIndirectCount);
    printf("%s\"maxSamplerLodBias\": %.9g", k++ ? ", " : "", (double)L->maxSamplerLodBias);
    printf("%s\"maxSamplerAnisotropy\": %.9g", k++ ? ", " : "", (double)L->maxSamplerAnisotropy);
    printf("%s\"maxViewports\": %u", k++ ? ", " : "", (unsigned)L->maxViewports);
    printf("%s\"maxViewportDimensions\": [%u,%u]", k++ ? ", " : "", (unsigned)L->maxViewportDimensions[0], (unsigned)L->maxViewportDimensions[1]);
    printf("%s\"viewportBoundsRange\": [%.9g,%.9g]", k++ ? ", " : "", (double)L->viewportBoundsRange[0], (double)L->viewportBoundsRange[1]);
    printf("%s\"viewportSubPixelBits\": %u", k++ ? ", " : "", (unsigned)L->viewportSubPixelBits);
    printf("%s\"minMemoryMapAlignment\": %llu", k++ ? ", " : "", (unsigned long long)L->minMemoryMapAlignment);
    printf("%s\"minTexelBufferOffsetAlignment\": %llu", k++ ? ", " : "", (unsigned long long)L->minTexelBufferOffsetAlignment);
    printf("%s\"minUniformBufferOffsetAlignment\": %llu", k++ ? ", " : "", (unsigned long long)L->minUniformBufferOffsetAlignment);
    printf("%s\"minStorageBufferOffsetAlignment\": %llu", k++ ? ", " : "", (unsigned long long)L->minStorageBufferOffsetAlignment);
    printf("%s\"minTexelOffset\": %d", k++ ? ", " : "", (int)L->minTexelOffset);
    printf("%s\"maxTexelOffset\": %u", k++ ? ", " : "", (unsigned)L->maxTexelOffset);
    printf("%s\"minTexelGatherOffset\": %d", k++ ? ", " : "", (int)L->minTexelGatherOffset);
    printf("%s\"maxTexelGatherOffset\": %u", k++ ? ", " : "", (unsigned)L->maxTexelGatherOffset);
    printf("%s\"minInterpolationOffset\": %.9g", k++ ? ", " : "", (double)L->minInterpolationOffset);
    printf("%s\"maxInterpolationOffset\": %.9g", k++ ? ", " : "", (double)L->maxInterpolationOffset);
    printf("%s\"subPixelInterpolationOffsetBits\": %u", k++ ? ", " : "", (unsigned)L->subPixelInterpolationOffsetBits);
    printf("%s\"maxFramebufferWidth\": %u", k++ ? ", " : "", (unsigned)L->maxFramebufferWidth);
    printf("%s\"maxFramebufferHeight\": %u", k++ ? ", " : "", (unsigned)L->maxFramebufferHeight);
    printf("%s\"maxFramebufferLayers\": %u", k++ ? ", " : "", (unsigned)L->maxFramebufferLayers);
    printf("%s\"framebufferColorSampleCounts\": %u", k++ ? ", " : "", (unsigned)L->framebufferColorSampleCounts);
    printf("%s\"framebufferDepthSampleCounts\": %u", k++ ? ", " : "", (unsigned)L->framebufferDepthSampleCounts);
    printf("%s\"framebufferStencilSampleCounts\": %u", k++ ? ", " : "", (unsigned)L->framebufferStencilSampleCounts);
    printf("%s\"framebufferNoAttachmentsSampleCounts\": %u", k++ ? ", " : "", (unsigned)L->framebufferNoAttachmentsSampleCounts);
    printf("%s\"maxColorAttachments\": %u", k++ ? ", " : "", (unsigned)L->maxColorAttachments);
    printf("%s\"sampledImageColorSampleCounts\": %u", k++ ? ", " : "", (unsigned)L->sampledImageColorSampleCounts);
    printf("%s\"sampledImageIntegerSampleCounts\": %u", k++ ? ", " : "", (unsigned)L->sampledImageIntegerSampleCounts);
    printf("%s\"sampledImageDepthSampleCounts\": %u", k++ ? ", " : "", (unsigned)L->sampledImageDepthSampleCounts);
    printf("%s\"sampledImageStencilSampleCounts\": %u", k++ ? ", " : "", (unsigned)L->sampledImageStencilSampleCounts);
    printf("%s\"storageImageSampleCounts\": %u", k++ ? ", " : "", (unsigned)L->storageImageSampleCounts);
    printf("%s\"maxSampleMaskWords\": %u", k++ ? ", " : "", (unsigned)L->maxSampleMaskWords);
    printf("%s\"timestampComputeAndGraphics\": %u", k++ ? ", " : "", (unsigned)L->timestampComputeAndGraphics);
    printf("%s\"timestampPeriod\": %.9g", k++ ? ", " : "", (double)L->timestampPeriod);
    printf("%s\"maxClipDistances\": %u", k++ ? ", " : "", (unsigned)L->maxClipDistances);
    printf("%s\"maxCullDistances\": %u", k++ ? ", " : "", (unsigned)L->maxCullDistances);
    printf("%s\"maxCombinedClipAndCullDistances\": %u", k++ ? ", " : "", (unsigned)L->maxCombinedClipAndCullDistances);
    printf("%s\"discreteQueuePriorities\": %u", k++ ? ", " : "", (unsigned)L->discreteQueuePriorities);
    printf("%s\"pointSizeRange\": [%.9g,%.9g]", k++ ? ", " : "", (double)L->pointSizeRange[0], (double)L->pointSizeRange[1]);
    printf("%s\"lineWidthRange\": [%.9g,%.9g]", k++ ? ", " : "", (double)L->lineWidthRange[0], (double)L->lineWidthRange[1]);
    printf("%s\"pointSizeGranularity\": %.9g", k++ ? ", " : "", (double)L->pointSizeGranularity);
    printf("%s\"lineWidthGranularity\": %.9g", k++ ? ", " : "", (double)L->lineWidthGranularity);
    printf("%s\"strictLines\": %u", k++ ? ", " : "", (unsigned)L->strictLines);
    printf("%s\"standardSampleLocations\": %u", k++ ? ", " : "", (unsigned)L->standardSampleLocations);
    printf("%s\"optimalBufferCopyOffsetAlignment\": %llu", k++ ? ", " : "", (unsigned long long)L->optimalBufferCopyOffsetAlignment);
    printf("%s\"optimalBufferCopyRowPitchAlignment\": %llu", k++ ? ", " : "", (unsigned long long)L->optimalBufferCopyRowPitchAlignment);
    printf("%s\"nonCoherentAtomSize\": %llu", k++ ? ", " : "", (unsigned long long)L->nonCoherentAtomSize);
    printf("},\n");
    printf("  \"subgroup\": {\"size\": %u, \"supported_stages\": %u, \"supported_operations\": %u, \"quad_operations_in_all_stages\": %u, "
           "\"max_multiview_view_count\": %u, \"max_per_set_descriptors\": %u, \"max_memory_allocation_size\": %llu},\n",
           v11.subgroupSize, v11.subgroupSupportedStages, v11.subgroupSupportedOperations, v11.subgroupQuadOperationsInAllStages,
           v11.maxMultiviewViewCount, v11.maxPerSetDescriptors, (unsigned long long)v11.maxMemoryAllocationSize);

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
#ifdef VK_EXT_transform_feedback
    FEAT(VkPhysicalDeviceTransformFeedbackFeaturesEXT, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TRANSFORM_FEEDBACK_FEATURES_EXT, "VK_EXT_transform_feedback", 0);
#endif
#ifdef VK_EXT_conditional_rendering
    FEAT(VkPhysicalDeviceConditionalRenderingFeaturesEXT, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CONDITIONAL_RENDERING_FEATURES_EXT, "VK_EXT_conditional_rendering", 0);
#endif
#ifdef VK_EXT_custom_border_color
    FEAT(VkPhysicalDeviceCustomBorderColorFeaturesEXT, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CUSTOM_BORDER_COLOR_FEATURES_EXT, "VK_EXT_custom_border_color", 0);
#endif
#ifdef VK_EXT_depth_clip_enable
    FEAT(VkPhysicalDeviceDepthClipEnableFeaturesEXT, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_CLIP_ENABLE_FEATURES_EXT, "VK_EXT_depth_clip_enable", 0);
#endif
#ifdef VK_EXT_image_2d_view_of_3d
    FEAT(VkPhysicalDeviceImage2DViewOf3DFeaturesEXT, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_2D_VIEW_OF_3D_FEATURES_EXT, "VK_EXT_image_2d_view_of_3d", 0);
#endif
    printf("\n  }\n}\n");
    vkDestroyInstance(inst, NULL);
    free(dev_ext); free(iext); free(qf);
#ifdef VK_KHR_video_queue
    free(qv);
#endif
    return 0;
}
