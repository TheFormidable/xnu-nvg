/* SPDX-License-Identifier: GPL-3.0-only
 * Real proprietary ICD preflight: dlopen, negotiate, create one VkInstance,
 * enumerate one physical NVIDIA RTX 5050. Never creates VkDevice or submits work.
 */
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef PFN_vkVoidFunction (*PFN_icd_gipa)(VkInstance, const char *);
#define LOAD_I(name) PFN_##name name = (PFN_##name)gipa(inst, #name); \
    if (!name) { fprintf(stderr, "ICD_PREFLIGHT FAIL missing %s\n", #name); goto fail; }

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "build/libnvg_vulkan.dylib";
    void *lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!lib) { fprintf(stderr, "ICD_PREFLIGHT FAIL dlopen: %s\n", dlerror()); return 2; }

    VkResult (*negotiate)(uint32_t *) = (VkResult (*)(uint32_t *))
        dlsym(lib, "vk_icdNegotiateLoaderICDInterfaceVersion");
    PFN_icd_gipa gipa = (PFN_icd_gipa)dlsym(lib, "vk_icdGetInstanceProcAddr");
    const char *(*identity)(void) = (const char *(*)(void))dlsym(lib, "nvg_backend_identity_v1");
    const char *(*backend_error)(void) = (const char *(*)(void))dlsym(lib, "nvg_backend_error_v1");
    int (*independent)(void) = (int (*)(void))dlsym(lib, "nvg_backend_independent_transport_v1");
    if (!negotiate || !gipa || !identity || !independent) {
        fprintf(stderr, "ICD_PREFLIGHT FAIL missing facade exports\n"); dlclose(lib); return 2;
    }
    if (dlsym(lib, "vkGetInstanceProcAddr")) {
        fprintf(stderr, "ICD_PREFLIGHT FAIL facade incorrectly exports loader symbol\n"); dlclose(lib); return 2;
    }
    if (independent() != 1) {
        fprintf(stderr, "ICD_PREFLIGHT FAIL independent NVGRM transport gate\n"); dlclose(lib); return 2;
    }

    uint32_t interface_version = 5;
    VkResult r = negotiate(&interface_version);
    printf("icd_interface=%u negotiate=%d\n", interface_version, r);
    if (r != VK_SUCCESS || interface_version < 5) {
        fprintf(stderr, "ICD_PREFLIGHT FAIL negotiation: %s\n",
                backend_error ? backend_error() : "no backend diagnostic");
        dlclose(lib); return 2;
    }
    const char *id = identity();
    if (!id || !strstr(id, "\"backend\":\"nvidia-proprietary\"") ||
        !strstr(id, "\"state\":\"ready\"") || !strstr(id, "\"nvk\":false") ||
        !strstr(id, "\"nak\":false")) {
        fprintf(stderr, "ICD_PREFLIGHT FAIL backend identity: %s\n", id ? id : "(null)");
        dlclose(lib); return 2;
    }
    printf("backend_identity=%s\n", id);

    VkInstance inst = VK_NULL_HANDLE;
    PFN_vkCreateInstance create_instance = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
    if (!create_instance) { fprintf(stderr, "ICD_PREFLIGHT FAIL missing vkCreateInstance\n"); dlclose(lib); return 2; }
    VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL,
        "xnu-nvg-icd-preflight", 1, "xnu-nvg", 1, VK_API_VERSION_1_3 };
    VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL,
        0, &app, 0, NULL, 0, NULL };
    r = create_instance(&ici, NULL, &inst);
    if (r != VK_SUCCESS || !inst) {
        fprintf(stderr, "ICD_PREFLIGHT FAIL vkCreateInstance=%d\n", r); dlclose(lib); return 2;
    }

    LOAD_I(vkEnumeratePhysicalDevices)
    LOAD_I(vkGetPhysicalDeviceProperties2)
    LOAD_I(vkEnumerateDeviceExtensionProperties)
    PFN_vkDestroyInstance vkDestroyInstance = (PFN_vkDestroyInstance)gipa(inst, "vkDestroyInstance");
    if (!vkDestroyInstance) { fprintf(stderr, "ICD_PREFLIGHT FAIL missing vkDestroyInstance\n"); goto fail; }

    uint32_t count = 0;
    r = vkEnumeratePhysicalDevices(inst, &count, NULL);
    if (r != VK_SUCCESS || count != 1) {
        fprintf(stderr, "ICD_PREFLIGHT FAIL physical-device count=%u result=%d\n", count, r);
        goto fail;
    }
    VkPhysicalDevice pd = VK_NULL_HANDLE;
    r = vkEnumeratePhysicalDevices(inst, &count, &pd);
    if (r != VK_SUCCESS || count != 1 || !pd) {
        fprintf(stderr, "ICD_PREFLIGHT FAIL physical-device enumeration=%d count=%u\n", r, count);
        goto fail;
    }

    VkPhysicalDeviceIDProperties idp = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES, NULL };
    VkPhysicalDeviceDriverProperties driver = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES, &idp };
    VkPhysicalDeviceProperties2 props = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &driver };
    vkGetPhysicalDeviceProperties2(pd, &props);
    printf("device=%s vendor=0x%04x device=0x%04x api=%u.%u.%u driver=%s driverID=%d\n",
        props.properties.deviceName, props.properties.vendorID, props.properties.deviceID,
        VK_API_VERSION_MAJOR(props.properties.apiVersion), VK_API_VERSION_MINOR(props.properties.apiVersion),
        VK_API_VERSION_PATCH(props.properties.apiVersion), driver.driverName, driver.driverID);
    if (props.properties.vendorID != 0x10de || props.properties.deviceID != 0x2d83 ||
        driver.driverID != VK_DRIVER_ID_NVIDIA_PROPRIETARY ||
        props.properties.apiVersion < VK_API_VERSION_1_3) {
        fprintf(stderr, "ICD_PREFLIGHT FAIL expected proprietary NVIDIA RTX 5050 / Vulkan 1.3+\n");
        goto fail;
    }

    uint32_t ext_count = 0;
    r = vkEnumerateDeviceExtensionProperties(pd, NULL, &ext_count, NULL);
    if (r != VK_SUCCESS) { fprintf(stderr, "ICD_PREFLIGHT FAIL extension count=%d\n", r); goto fail; }
    VkExtensionProperties *exts = calloc(ext_count ? ext_count : 1, sizeof(*exts));
    if (!exts) { fprintf(stderr, "ICD_PREFLIGHT FAIL extension allocation\n"); goto fail; }
    uint32_t ext_got = ext_count;
    r = vkEnumerateDeviceExtensionProperties(pd, NULL, &ext_got, exts);
    if (r != VK_SUCCESS || ext_got != ext_count) {
        fprintf(stderr, "ICD_PREFLIGHT FAIL extension enumeration=%d count=%u/%u\n", r, ext_got, ext_count);
        free(exts); goto fail;
    }
    printf("device_extensions=%u\n", ext_count);
    for (uint32_t i = 0; i < ext_count; i++)
        printf("extension=%s version=%u\n", exts[i].extensionName, exts[i].specVersion);
    free(exts);
    printf("deviceUUID=");
    for (unsigned i = 0; i < VK_UUID_SIZE; i++) printf("%02x", idp.deviceUUID[i]);
    printf("\ndriverUUID=");
    for (unsigned i = 0; i < VK_UUID_SIZE; i++) printf("%02x", idp.driverUUID[i]);
    printf("\nICD_PREFLIGHT PASS instance=created physical_devices=1 device_created=no gpu_work=no\n");
    vkDestroyInstance(inst, NULL);
    dlclose(lib);
    return 0;

fail:
    if (inst) {
        PFN_vkDestroyInstance destroy_instance = (PFN_vkDestroyInstance)gipa(inst, "vkDestroyInstance");
        if (destroy_instance) destroy_instance(inst, NULL);
    }
    dlclose(lib);
    return 1;
}
