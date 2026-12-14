/* Stage 145 smoke test of libnvg_vulkan.dylib in an ordinary process (no Python worker).
 * Mirrors the Stage 142 reference: instance, one physical GPU (10de:2d83), device, queue,
 * host-coherent buffer, one bounded GPU fill, CPU readback of every word. Then prints the
 * identity JSON, UUIDs and the extensions the NVVM thread asked about. Any failure of a
 * submission or fence exits 3 without freeing possibly in-flight objects. */
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <stdio.h>
#include <time.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <mach-o/dyld.h>
static const char *nvk_image(void){for(uint32_t i=0;i<_dyld_image_count();i++){const char *n=_dyld_get_image_name(i);if(n&&(strstr(n,"libvulkan_nouveau")||strstr(n,"libvulkan.1")))return n;}return NULL;}

typedef PFN_vkVoidFunction (*PFN_icd_gipa)(VkInstance, const char *);
static PFN_icd_gipa gipa;
#define I(name) PFN_##name name = (PFN_##name)gipa(inst, #name); if (!name) { printf("INPROC_SMOKE FAIL missing %s\n", #name); return 2; }
#define D(name) PFN_##name name = (PFN_##name)gdpa(dev, #name); if (!name) { printf("INPROC_SMOKE FAIL missing %s\n", #name); return 2; }
static void uuid(const char *label, const uint8_t u[16]) {
    printf("%s=", label); for (int i = 0; i < 16; i++) printf("%02x", u[i]); printf("\n");
}
static int csv_has(const char *csv, const char *needle) {
    if (!csv || !needle) return 0;
    const size_t n = strlen(needle);
    while (*csv) {
        while (*csv == ',') csv++;
        const char *end = strchr(csv, ',');
        const size_t len = end ? (size_t)(end - csv) : strlen(csv);
        if (len == n && !memcmp(csv, needle, n)) return 1;
        if (!end) break;
        csv = end + 1;
    }
    return 0;
}

int main(int argc, char **argv) {
    const char *lib = argc > 1 ? argv[1] : "build/libnvg_vulkan.dylib";
    int cycles = argc > 2 ? atoi(argv[2]) : 1;
    void *h = dlopen(lib, RTLD_NOW | RTLD_LOCAL);
    if (!h) { printf("INPROC_SMOKE FAIL dlopen %s\n", dlerror()); return 2; }
    VkResult (*neg)(uint32_t *) = (VkResult (*)(uint32_t *))dlsym(h, "vk_icdNegotiateLoaderICDInterfaceVersion");
    gipa = (PFN_icd_gipa)dlsym(h, "vk_icdGetInstanceProcAddr");
    const char *(*identity)(void) = (const char *(*)(void))dlsym(h, "nvg_backend_identity_v1");
    int (*owner)(const void *, const char **, uint64_t *) = (int (*)(const void *, const char **, uint64_t *))dlsym(h, "nvg_backend_owner_v1");
    int (*rmstats)(uint64_t *) = (int (*)(uint64_t *))dlsym(h, "nvg_backend_rm_stats_v1");
    if (!neg || !gipa || !identity || !owner) { printf("INPROC_SMOKE FAIL exports\n"); return 2; }
    if (dlsym(h, "vkGetInstanceProcAddr")) { printf("INPROC_SMOKE FAIL facade exports a loader symbol\n"); return 2; }
    uint32_t v = 5; VkResult r = neg(&v);
    printf("negotiate=%d version=%u\n", r, v);
    if (r) { const char *(*err)(void) = (const char *(*)(void))dlsym(h, "nvg_backend_error_v1"); printf("INPROC_SMOKE FAIL load: %s\n", err ? err() : "?"); return 2; }
    printf("identity=%s\n", identity());
    VkInstance inst = VK_NULL_HANDLE;
    PFN_vkCreateInstance vkCreateInstance = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
    VkApplicationInfo ai = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, "xnu-nvg-inproc", 1, "xnu-nvg", 1, VK_API_VERSION_1_3 };
    VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &ai, 0, NULL, 0, NULL };
    if (!vkCreateInstance || (r = vkCreateInstance(&ici, NULL, &inst)) || !inst) { printf("INPROC_SMOKE FAIL vkCreateInstance %d\n", r); return 2; }
    I(vkEnumeratePhysicalDevices) I(vkGetPhysicalDeviceProperties2) I(vkGetPhysicalDeviceQueueFamilyProperties)
    I(vkGetPhysicalDeviceMemoryProperties) I(vkCreateDevice) I(vkGetDeviceProcAddr) I(vkDestroyInstance)
    I(vkEnumerateDeviceExtensionProperties)
    const char *mod = NULL; uint64_t off = 0;
    if (owner((const void *)vkCreateDevice, &mod, &off)) printf("vkCreateDevice owner=%s+0x%llx\n", mod, (unsigned long long)off);
    else { printf("INPROC_SMOKE FAIL vkCreateDevice outside the vendor closure\n"); return 2; }
    uint32_t n = 0; vkEnumeratePhysicalDevices(inst, &n, NULL);
    VkPhysicalDevice pds[4]; if (n != 1) { printf("INPROC_SMOKE FAIL physical count %u\n", n); return 2; }
    vkEnumeratePhysicalDevices(inst, &n, pds);
    VkPhysicalDeviceIDProperties idp = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES };
    VkPhysicalDeviceDriverProperties drv = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES, &idp };
    VkPhysicalDeviceProperties2 p2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &drv };
    vkGetPhysicalDeviceProperties2(pds[0], &p2);
    printf("device=%s vendor=0x%x id=0x%x api=%u.%u.%u driver=%s (%s) driverID=%d\n", p2.properties.deviceName, p2.properties.vendorID, p2.properties.deviceID,
           VK_API_VERSION_MAJOR(p2.properties.apiVersion), VK_API_VERSION_MINOR(p2.properties.apiVersion), VK_API_VERSION_PATCH(p2.properties.apiVersion),
           drv.driverName, drv.driverInfo, drv.driverID);
    uuid("pipelineCacheUUID", p2.properties.pipelineCacheUUID); uuid("deviceUUID", idp.deviceUUID); uuid("driverUUID", idp.driverUUID);
    if (p2.properties.vendorID != 0x10de || p2.properties.deviceID != 0x2d83 || drv.driverID != VK_DRIVER_ID_NVIDIA_PROPRIETARY) {
        printf("INPROC_SMOKE FAIL not the proprietary NVIDIA driver on the RTX 5050\n"); return 2; }
    uint32_t ne = 0; vkEnumerateDeviceExtensionProperties(pds[0], NULL, &ne, NULL);
    VkExtensionProperties *ex = calloc(ne, sizeof *ex); vkEnumerateDeviceExtensionProperties(pds[0], NULL, &ne, ex);
    uint32_t low_latency2_spec = 0;
    printf("device_extensions=%u", ne);
    for (uint32_t i = 0; i < ne; i++) {
        printf("%s%s", i ? "," : " ", ex[i].extensionName);
        if (!strcmp(ex[i].extensionName, "VK_NV_low_latency2"))
            low_latency2_spec = ex[i].specVersion;
    }
    printf("\nVK_NV_low_latency2_spec_version=%u\n", low_latency2_spec);
    free(ex);
    const char *requested_exts = getenv("NVG_TEST_EXTS");
    if (csv_has(requested_exts, "VK_NV_low_latency2") &&
        low_latency2_spec < 3) {
        printf("INPROC_SMOKE FAIL VK_NV_low_latency2 revision %u; revision 3 required for explicit frame attribution\n",
               low_latency2_spec);
        return 2;
    }
    VkPhysicalDeviceMemoryProperties mp; vkGetPhysicalDeviceMemoryProperties(pds[0], &mp);
    uint32_t qn = 8; VkQueueFamilyProperties qf[8]; vkGetPhysicalDeviceQueueFamilyProperties(pds[0], &qn, qf);
    uint32_t fam = UINT32_MAX; for (uint32_t i = 0; i < qn; i++) if ((qf[i].queueFlags & 3) == 3) { fam = i; break; }
    if (fam == UINT32_MAX) { printf("INPROC_SMOKE FAIL no graphics+compute family\n"); return 2; }
    if (getenv("NVG_TEST_EXTS")) {   /* probe: a device with each listed extension alone (diagnostics, nothing kept) */
        char list[4096]; snprintf(list, sizeof list, "%s", getenv("NVG_TEST_EXTS"));
        PFN_vkDestroyDevice dd = NULL;
        for (char *save = NULL, *e = strtok_r(list, ",", &save); e; e = strtok_r(NULL, ",", &save)) {
            float prio = 1; VkDeviceQueueCreateInfo qci = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, fam, 1, &prio };
            const char *one[1] = { e };
            VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, NULL, 0, 1, &qci, 0, NULL, 1, one, NULL };
            VkDevice dev = VK_NULL_HANDLE;
            r = vkCreateDevice(pds[0], &dci, NULL, &dev);
            printf("EXT_PROBE %s -> %d\n", e, r); fflush(stdout);
            if (r == VK_SUCCESS && dev) {
                if (!strcmp(e, "VK_NV_low_latency2")) {
                    static const char *const commands[] = {
                        "vkGetLatencyTimingsNV", "vkLatencySleepNV", "vkQueueNotifyOutOfBandNV",
                        "vkSetLatencyMarkerNV", "vkSetLatencySleepModeNV"
                    };
                    int missing = 0;
                    for (size_t k = 0; k < sizeof commands / sizeof commands[0]; k++) {
                        PFN_vkVoidFunction fn = vkGetDeviceProcAddr(dev, commands[k]);
                        const char *fn_module = NULL;
                        uint64_t fn_offset = 0;
                        const int vendor_owned = fn && owner((const void *)fn, &fn_module, &fn_offset);
                        printf("LOW_LATENCY2_ENTRY %s %s owner=%s+0x%llx\n",
                               commands[k], fn ? (vendor_owned ? "RESOLVED_VENDOR" : "RESOLVED_UNVERIFIED") : "MISSING",
                               fn_module ? fn_module : "?",
                               (unsigned long long)fn_offset);
                        if (!fn || !vendor_owned) missing++;
                    }
                    if (missing) { dd = (PFN_vkDestroyDevice)vkGetDeviceProcAddr(dev, "vkDestroyDevice"); if (dd) dd(dev, NULL); return 2; }
                }
                dd = (PFN_vkDestroyDevice)vkGetDeviceProcAddr(dev, "vkDestroyDevice");
                if (dd) dd(dev, NULL);
            }
        }
    }
    int passed = 0;
    for (int c = 0; c < cycles; c++) {
        float prio = 1; VkDeviceQueueCreateInfo qci = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, fam, 1, &prio };
        VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, NULL, 0, 1, &qci, 0, NULL, 0, NULL, NULL };
        VkDevice dev = VK_NULL_HANDLE;
        if ((r = vkCreateDevice(pds[0], &dci, NULL, &dev)) || !dev) { printf("INPROC_SMOKE FAIL vkCreateDevice %d\n", r); return 2; }
        PFN_vkGetDeviceProcAddr gdpa = vkGetDeviceProcAddr;
        D(vkGetDeviceQueue) D(vkCreateBuffer) D(vkGetBufferMemoryRequirements) D(vkAllocateMemory) D(vkBindBufferMemory) D(vkMapMemory)
        D(vkCreateCommandPool) D(vkAllocateCommandBuffers) D(vkBeginCommandBuffer) D(vkEndCommandBuffer) D(vkCmdFillBuffer)
        D(vkCmdPipelineBarrier) D(vkCreateFence) D(vkQueueSubmit) D(vkWaitForFences) D(vkDestroyFence) D(vkDestroyCommandPool)
        D(vkUnmapMemory) D(vkFreeMemory) D(vkDestroyBuffer) D(vkDestroyDevice)
        VkQueue q; vkGetDeviceQueue(dev, fam, 0, &q);
        const VkDeviceSize size = 65536;
        VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, size, VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, 0, 0, NULL };
        VkBuffer buf; if (vkCreateBuffer(dev, &bi, NULL, &buf)) { printf("INPROC_SMOKE FAIL buffer\n"); return 2; }
        VkMemoryRequirements req; vkGetBufferMemoryRequirements(dev, buf, &req);
        uint32_t mt = UINT32_MAX;
        for (uint32_t i = 0; i < mp.memoryTypeCount; i++) if ((req.memoryTypeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & 6) == 6) { mt = i; break; }
        VkMemoryAllocateInfo mai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, req.size, mt };
        VkDeviceMemory mem; if (mt == UINT32_MAX || vkAllocateMemory(dev, &mai, NULL, &mem) || vkBindBufferMemory(dev, buf, mem, 0)) { printf("INPROC_SMOKE FAIL memory\n"); return 2; }
        uint32_t *ptr; if (vkMapMemory(dev, mem, 0, size, 0, (void **)&ptr)) { printf("INPROC_SMOKE FAIL map\n"); return 2; }
        memset(ptr, 0x5a, size);
        VkCommandPoolCreateInfo pci = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, 0, fam };
        VkCommandPool pool; vkCreateCommandPool(dev, &pci, NULL, &pool);
        VkCommandBufferAllocateInfo cai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, pool, 0, 1 };
        VkCommandBuffer cmd; vkAllocateCommandBuffers(dev, &cai, &cmd);
        VkCommandBufferBeginInfo cbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, 1, NULL };
        vkBeginCommandBuffer(cmd, &cbi);
        const uint32_t pattern = 0x13579bdfu ^ (uint32_t)c;
        vkCmdFillBuffer(cmd, buf, 0, size, pattern);
        VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT };
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
        vkEndCommandBuffer(cmd);
        VkFenceCreateInfo fci = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
        VkFence fence; vkCreateFence(dev, &fci, NULL, &fence);
        VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, 0, NULL, NULL, 1, &cmd, 0, NULL };
        if ((r = vkQueueSubmit(q, 1, &si, fence))) { printf("INPROC_SMOKE UNCERTAIN submit %d\n", r); fflush(stdout); _exit(3); }
        if ((r = vkWaitForFences(dev, 1, &fence, VK_TRUE, 5000000000ull))) { printf("INPROC_SMOKE UNCERTAIN fence %d\n", r); fflush(stdout); _exit(3); }
        if (getenv("NVG_TEST_FENCES")) {   /* fence churn: create, submit empty, wait, destroy (resource-leak probe) */
            int nf = atoi(getenv("NVG_TEST_FENCES"));
            double lat[4096]; int nl = 0;
            for (int k = 0; k < nf; k++) {
                struct timespec t0, t1;
                VkFence f2 = VK_NULL_HANDLE; VkResult fr = vkCreateFence(dev, &fci, NULL, &f2);
                if (fr) { printf("FENCE_CHURN FAIL create %d at %d\n", fr, k); fflush(stdout); break; }
                clock_gettime(CLOCK_MONOTONIC, &t0);
                if ((fr = vkQueueSubmit(q, 0, NULL, f2)) || (fr = vkWaitForFences(dev, 1, &f2, VK_TRUE, 5000000000ull))) {
                    printf("FENCE_CHURN FAIL submit/wait %d at %d\n", fr, k); fflush(stdout); _exit(3); }
                clock_gettime(CLOCK_MONOTONIC, &t1);
                if (nl < 4096) lat[nl++] = (t1.tv_sec - t0.tv_sec) * 1e6 + (t1.tv_nsec - t0.tv_nsec) / 1e3;
                vkDestroyFence(dev, f2, NULL);
                if (k + 1 == nf) {
                    for (int a = 1; a < nl; a++) for (int b = a; b > 0 && lat[b - 1] > lat[b]; b--) { double t = lat[b]; lat[b] = lat[b - 1]; lat[b - 1] = t; }
                    printf("FENCE_CHURN PASS %d fences; empty submit -> fence wait returned: p50 %.1f us p90 %.1f us p99 %.1f us\n",
                           nf, lat[nl / 2], lat[nl * 9 / 10], lat[nl * 99 / 100]);
                }
            }
        }
        size_t ok = 0; for (size_t i = 0; i < size / 4; i++) ok += ptr[i] == pattern;
        printf("cycle %d: gpu fill %zu/%zu words\n", c, ok, (size_t)(size / 4));
        vkDestroyFence(dev, fence, NULL); vkDestroyCommandPool(dev, pool, NULL); vkUnmapMemory(dev, mem);
        vkDestroyBuffer(dev, buf, NULL); vkFreeMemory(dev, mem, NULL); vkDestroyDevice(dev, NULL);
        if (ok == size / 4) passed++;
    }
    vkDestroyInstance(inst, NULL);
    uint64_t st[7] = {0};
    if (rmstats && !rmstats(st)) printf("rm_descriptors opened=%llu closed=%llu open_failed=%llu close_failed=%llu\n",
                                        (unsigned long long)st[0], (unsigned long long)st[1], (unsigned long long)st[3], (unsigned long long)st[4]);
    printf("INPROC_SMOKE %s cycles=%d/%d nvk_loaded=%s\n", passed == cycles ? "PASS" : "FAIL", passed, cycles,
           nvk_image() ? nvk_image() : "no");
    return passed == cycles ? 0 : 1;
}
