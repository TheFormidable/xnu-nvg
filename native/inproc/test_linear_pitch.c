/* Which row pitch the proprietary driver gives a linear image, and whether an explicit pitch (VK_EXT_image_drm_format_modifier,
 * the LINEAR modifier) is kept. One device, images created and destroyed, no memory bound, no queue work, nothing
 * submitted: a query only (K1 24H241: IOSurface rows are 64-byte aligned, the exact import of a window refuses rows the
 * driver lays out at 256). Usage: test_linear_pitch libnvg_vulkan.dylib */
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef PFN_vkVoidFunction (*PFN_icd_gipa)(VkInstance, const char *);
static PFN_icd_gipa gipa;
#define I(name) PFN_##name name = (PFN_##name)gipa(inst, #name); if (!name) { printf("LINPITCH FAIL missing %s\n", #name); return 2; }
#define D(name) PFN_##name name = (PFN_##name)gdpa(dev, #name); if (!name) { printf("LINPITCH FAIL missing %s\n", #name); return 2; }

int main(int argc, char **argv)
{
    void *h = dlopen(argc > 1 ? argv[1] : "build/libnvg_vulkan.dylib", RTLD_NOW | RTLD_LOCAL);
    if (!h) { printf("LINPITCH FAIL dlopen %s\n", dlerror()); return 2; }
    VkResult (*neg)(uint32_t *) = (VkResult (*)(uint32_t *))dlsym(h, "vk_icdNegotiateLoaderICDInterfaceVersion");
    gipa = (PFN_icd_gipa)dlsym(h, "vk_icdGetInstanceProcAddr");
    if (!neg || !gipa) { printf("LINPITCH FAIL exports\n"); return 2; }
    uint32_t v = 5; VkResult r = neg(&v);
    if (r) { printf("LINPITCH FAIL negotiate %d\n", r); return 2; }
    VkInstance inst = VK_NULL_HANDLE;
    PFN_vkCreateInstance vkCreateInstance = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
    VkApplicationInfo ai = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, "xnu-nvg-linpitch", 1, "xnu-nvg", 1, VK_API_VERSION_1_3 };
    VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &ai, 0, NULL, 0, NULL };
    if (!vkCreateInstance || (r = vkCreateInstance(&ici, NULL, &inst)) || !inst) { printf("LINPITCH FAIL vkCreateInstance %d\n", r); return 2; }
    I(vkEnumeratePhysicalDevices) I(vkGetPhysicalDeviceQueueFamilyProperties) I(vkCreateDevice) I(vkGetDeviceProcAddr)
    I(vkGetPhysicalDeviceImageFormatProperties2) I(vkDestroyInstance)
    uint32_t n = 1; VkPhysicalDevice pd;
    if (vkEnumeratePhysicalDevices(inst, &n, &pd) < 0 || n != 1) { printf("LINPITCH FAIL physical devices\n"); return 2; }
    uint32_t qn = 8; VkQueueFamilyProperties qf[8]; vkGetPhysicalDeviceQueueFamilyProperties(pd, &qn, qf);
    uint32_t fam = 0; for (uint32_t i = 0; i < qn; i++) if ((qf[i].queueFlags & 3) == 3) { fam = i; break; }
    const char *exts[] = { "VK_EXT_image_drm_format_modifier", "VK_KHR_external_memory_fd", "VK_KHR_external_memory" };
    float prio = 1; VkDeviceQueueCreateInfo qci = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, fam, 1, &prio };
    VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, NULL, 0, 1, &qci, 0, NULL, 3, exts, NULL };
    VkDevice dev = VK_NULL_HANDLE;
    if ((r = vkCreateDevice(pd, &dci, NULL, &dev)) || !dev) { printf("LINPITCH FAIL vkCreateDevice with the modifier extension %d\n", r); return 2; }
    PFN_vkGetDeviceProcAddr gdpa = vkGetDeviceProcAddr;
    D(vkCreateImage) D(vkDestroyImage) D(vkGetImageSubresourceLayout) D(vkGetImageMemoryRequirements) D(vkDestroyDevice)
    static const struct { const char *name; uint32_t w, h, bpe; VkFormat f; } cases[] = {
        { "BGRA8 44x24", 44, 24, 4, VK_FORMAT_B8G8R8A8_UNORM },
        { "RGBA8 38x32", 38, 32, 4, VK_FORMAT_R8G8B8A8_UNORM },
        { "BGRA8 161x161", 161, 161, 4, VK_FORMAT_B8G8R8A8_UNORM },
        { "BGRA8 1324x940", 1324, 940, 4, VK_FORMAT_B8G8R8A8_UNORM },
        { "BGRA8 1920x1080", 1920, 1080, 4, VK_FORMAT_B8G8R8A8_UNORM },
        { "BGRA8 71x209", 71, 209, 4, VK_FORMAT_B8G8R8A8_UNORM },
    };
    const VkImageUsageFlags use = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    int explicit_kept = 0, explicit_total = 0;
    for (unsigned c = 0; c < sizeof cases / sizeof *cases; c++) {
        const uint64_t tight = (uint64_t)cases[c].w * cases[c].bpe;
        const uint64_t io64 = (tight + 63) / 64 * 64;   /* what IOSurface gives */
        for (int mode = 0; mode < 2; mode++) {   /* 0: plain LINEAR, 1: the LINEAR modifier with the IOSurface pitch */
            VkSubresourceLayout pl = { 0, 0, io64, 0, 0 };
            VkImageDrmFormatModifierExplicitCreateInfoEXT eci = { VK_STRUCTURE_TYPE_IMAGE_DRM_FORMAT_MODIFIER_EXPLICIT_CREATE_INFO_EXT,
                                                                  NULL, 0, 1, &pl };
            VkImageCreateInfo ci = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, mode ? (const void *)&eci : NULL, 0, VK_IMAGE_TYPE_2D, cases[c].f,
                                     { cases[c].w, cases[c].h, 1 }, 1, 1, VK_SAMPLE_COUNT_1_BIT,
                                     mode ? VK_IMAGE_TILING_DRM_FORMAT_MODIFIER_EXT : VK_IMAGE_TILING_LINEAR, use,
                                     VK_SHARING_MODE_EXCLUSIVE, 0, NULL, VK_IMAGE_LAYOUT_UNDEFINED };
            VkImage img = VK_NULL_HANDLE;
            r = vkCreateImage(dev, &ci, NULL, &img);
            if (r || !img) { printf("LINPITCH %-16s %-8s asked %llu: vkCreateImage %d\n", cases[c].name, mode ? "modifier" : "linear",
                                   (unsigned long long)io64, r); continue; }
            VkImageSubresource sr = { mode ? VK_IMAGE_ASPECT_MEMORY_PLANE_0_BIT_EXT : VK_IMAGE_ASPECT_COLOR_BIT, 0, 0 };
            VkSubresourceLayout got; memset(&got, 0, sizeof got);
            vkGetImageSubresourceLayout(dev, img, &sr, &got);
            VkMemoryRequirements mr; memset(&mr, 0, sizeof mr); vkGetImageMemoryRequirements(dev, img, &mr);
            printf("LINPITCH %-16s %-8s tight %llu iosurface %llu -> driver row %llu offset %llu size %llu (alloc %llu)%s\n",
                   cases[c].name, mode ? "modifier" : "linear", (unsigned long long)tight, (unsigned long long)io64,
                   (unsigned long long)got.rowPitch, (unsigned long long)got.offset, (unsigned long long)got.size,
                   (unsigned long long)mr.size, mode && got.rowPitch == io64 && !got.offset ? "  KEPT" : "");
            if (mode) { explicit_total++; if (got.rowPitch == io64 && !got.offset) explicit_kept++; }
            vkDestroyImage(dev, img, NULL);
        }
    }
    printf("LINPITCH explicit pitch kept %d of %d\n", explicit_kept, explicit_total);
    vkDestroyDevice(dev, NULL);
    printf("LINPITCH DONE\n");
    return 0;
}
