/* Stage 145 probe (group C, zero-copy): what NVIDIA's ICD asks RM when Vulkan memory is exported to an opaque fd
 * and imported back (VK_KHR_external_memory_fd). Instance, device, one 4 MiB device-local allocation with an
 * export chain, vkGetMemoryFdKHR, then vkAllocateMemory importing that fd. No command buffer, no submission.
 * Run with NVG_IO_TRACE=1 to see the RM controls (NVG_CONTROL_RESULT / NVG_CONTROL_REFUSED lines).
 * Exit: 0 both steps worked, 1 a step was refused (the result line says which), 2 setup failed. */
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef PFN_vkVoidFunction (*PFN_icd_gipa)(VkInstance, const char *);
static PFN_icd_gipa gipa;
#define I(name) PFN_##name name = (PFN_##name)gipa(inst, #name); if (!name) { printf("IMPORT_FD FAIL missing %s\n", #name); return 2; }
#define D(name) PFN_##name name = (PFN_##name)vkGetDeviceProcAddr(dev, #name); if (!name) { printf("IMPORT_FD FAIL missing %s\n", #name); return 2; }

int main(int argc, char **argv) {
    const char *lib = argc > 1 ? argv[1] : "build/libnvg_vulkan.dylib";
    void *h = dlopen(lib, RTLD_NOW | RTLD_LOCAL);
    if (!h) { printf("IMPORT_FD FAIL dlopen %s\n", dlerror()); return 2; }
    VkResult (*neg)(uint32_t *) = (VkResult (*)(uint32_t *))dlsym(h, "vk_icdNegotiateLoaderICDInterfaceVersion");
    gipa = (PFN_icd_gipa)dlsym(h, "vk_icdGetInstanceProcAddr");
    if (!neg || !gipa) { printf("IMPORT_FD FAIL exports\n"); return 2; }
    uint32_t v = 5; VkResult r = neg(&v);
    if (r) { printf("IMPORT_FD FAIL negotiate %d\n", r); return 2; }
    VkInstance inst = VK_NULL_HANDLE;
    PFN_vkCreateInstance vkCreateInstance = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
    VkApplicationInfo ai = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, "xnu-nvg-import-fd", 1, "xnu-nvg", 1, VK_API_VERSION_1_3 };
    VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &ai, 0, NULL, 0, NULL };
    if (!vkCreateInstance || (r = vkCreateInstance(&ici, NULL, &inst)) || !inst) { printf("IMPORT_FD FAIL vkCreateInstance %d\n", r); return 2; }
    I(vkEnumeratePhysicalDevices) I(vkGetPhysicalDeviceQueueFamilyProperties) I(vkGetPhysicalDeviceMemoryProperties)
    I(vkCreateDevice) I(vkGetDeviceProcAddr) I(vkDestroyInstance)
    uint32_t n = 1; VkPhysicalDevice pd;
    if (vkEnumeratePhysicalDevices(inst, &n, &pd) < 0 || n != 1) { printf("IMPORT_FD FAIL physical device\n"); return 2; }
    uint32_t qn = 8; VkQueueFamilyProperties qf[8]; vkGetPhysicalDeviceQueueFamilyProperties(pd, &qn, qf);
    uint32_t fam = UINT32_MAX; for (uint32_t i = 0; i < qn; i++) if ((qf[i].queueFlags & 3) == 3) { fam = i; break; }
    if (fam == UINT32_MAX) { printf("IMPORT_FD FAIL no graphics+compute family\n"); return 2; }
    VkPhysicalDeviceMemoryProperties mp; vkGetPhysicalDeviceMemoryProperties(pd, &mp);
    uint32_t mt = UINT32_MAX;
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
        if (mp.memoryTypes[i].propertyFlags == VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) { mt = i; break; }
    if (mt == UINT32_MAX) { printf("IMPORT_FD FAIL no device-local type\n"); return 2; }
    float prio = 1; VkDeviceQueueCreateInfo qci = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, fam, 1, &prio };
    const char *exts[] = { "VK_KHR_external_memory_fd" };
    VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, NULL, 0, 1, &qci, 0, NULL, 1, exts, NULL };
    VkDevice dev = VK_NULL_HANDLE;
    if ((r = vkCreateDevice(pd, &dci, NULL, &dev)) || !dev) { printf("IMPORT_FD FAIL vkCreateDevice %d\n", r); return 2; }
    D(vkAllocateMemory) D(vkFreeMemory) D(vkGetMemoryFdKHR) D(vkDestroyDevice)
    const VkDeviceSize size = 4u << 20;
    VkExportMemoryAllocateInfo exi = { VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO, NULL, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
    VkMemoryAllocateInfo mai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &exi, size, mt };
    VkDeviceMemory src = VK_NULL_HANDLE, dst = VK_NULL_HANDLE;
    r = vkAllocateMemory(dev, &mai, NULL, &src);
    printf("IMPORT_FD step=export_alloc type=%u result=%d\n", mt, r);
    int rc = 0, fd = -1;
    if (r) rc = 1;
    else {
        VkMemoryGetFdInfoKHR gfi = { VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR, NULL, src, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
        r = vkGetMemoryFdKHR(dev, &gfi, &fd);
        printf("IMPORT_FD step=get_fd result=%d fd=%d\n", r, fd);
        if (r || fd < 0) rc = 1;
        else {
            VkImportMemoryFdInfoKHR imp = { VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR, NULL, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT, fd };
            VkMemoryAllocateInfo iai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &imp, size, mt };
            r = vkAllocateMemory(dev, &iai, NULL, &dst);
            printf("IMPORT_FD step=import result=%d\n", r);
            if (r) { rc = 1; close(fd); }   /* a successful import owns the fd */
        }
    }
    if (dst) vkFreeMemory(dev, dst, NULL);
    if (src) vkFreeMemory(dev, src, NULL);
    vkDestroyDevice(dev, NULL);
    vkDestroyInstance(inst, NULL);
    printf("IMPORT_FD %s\n", rc ? "REFUSED" : "PASS");
    return rc;
}
