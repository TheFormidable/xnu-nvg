/* SPDX-License-Identifier: GPL-3.0-only
 *
 * NVGA D-A12 measurement: how fast the GPU's copy engines move a surface between VRAM and system memory on this
 * machine, through NVIDIA's own Vulkan driver (libnvg_vulkan.dylib, the 620.70.06 ICD) over NVGRM. A3a measured the
 * CPU path through BAR1 at 1.3 GB/s writing and 9 MiB/s reading; page-off is meant to move to a copy engine. Nothing
 * here is NVGA code: it only measures the hardware path NVGA's copy channel would use, with the same driver.
 *
 *   nvga_vkcopy <libnvg_vulkan.dylib> [MiB ...]        default: 8 40 200
 *
 * For each size, on the dedicated transfer queue family (a copy engine) and on the graphics family:
 *   VRAM <- host (page-on) and host <- VRAM (page-off) with vkCmdCopyBuffer; the VRAM buffer is DEVICE_LOCAL and not
 *   host visible, the host buffer HOST_VISIBLE (HOST_CACHED when offered, as a page-off target should be). Each copy
 *   is timed from submit to fence (median of 5), and the data that came back is compared word for word.
 * Each size is also timed with REPS copies in one submit: the slope between 1 and REPS is the engine's rate without
 * the fixed per-submit latency (about 10 ms per fenced submit over NVGRM in the 12th K1 boot), the intercept that latency.
 * It also times a CPU read of HOST_VISIBLE|DEVICE_LOCAL memory (the BAR path from user space), for comparison.
 * Every failure exits non-zero; a submit or fence failure exits 3 without freeing in-flight objects.
 * Built like native/inproc/test_inproc_icd.c (the Stage 142/145 smoke test), which it follows.
 */
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

typedef PFN_vkVoidFunction (*PFN_icd_gipa)(VkInstance, const char *);
static PFN_icd_gipa gipa;
#define I(name) PFN_##name name = (PFN_##name)gipa(inst, #name); if (!name) { printf("VKCOPY FAIL missing %s\n", #name); return 2; }
#define D(name) name = (PFN_##name)gdpa(dev, #name); if (!name) { printf("VKCOPY FAIL missing %s\n", #name); return 2; }

static PFN_vkGetDeviceQueue vkGetDeviceQueue; static PFN_vkCreateBuffer vkCreateBuffer;
static PFN_vkGetBufferMemoryRequirements vkGetBufferMemoryRequirements; static PFN_vkAllocateMemory vkAllocateMemory;
static PFN_vkBindBufferMemory vkBindBufferMemory; static PFN_vkMapMemory vkMapMemory;
static PFN_vkCreateCommandPool vkCreateCommandPool; static PFN_vkAllocateCommandBuffers vkAllocateCommandBuffers;
static PFN_vkBeginCommandBuffer vkBeginCommandBuffer; static PFN_vkEndCommandBuffer vkEndCommandBuffer;
static PFN_vkCmdCopyBuffer vkCmdCopyBuffer; static PFN_vkCmdPipelineBarrier vkCmdPipelineBarrier;
static PFN_vkCreateFence vkCreateFence; static PFN_vkQueueSubmit vkQueueSubmit; static PFN_vkWaitForFences vkWaitForFences;
static PFN_vkResetFences vkResetFences; static PFN_vkResetCommandPool vkResetCommandPool;
static PFN_vkDestroyFence vkDestroyFence; static PFN_vkDestroyCommandPool vkDestroyCommandPool;
static PFN_vkUnmapMemory vkUnmapMemory; static PFN_vkFreeMemory vkFreeMemory; static PFN_vkDestroyBuffer vkDestroyBuffer;
static PFN_vkDestroyDevice vkDestroyDevice; static PFN_vkInvalidateMappedMemoryRanges vkInvalidateMappedMemoryRanges;

static VkPhysicalDeviceMemoryProperties mp;
static VkDevice dev;
static int failed;

static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static uint32_t pat(size_t i, uint32_t salt) { uint32_t x = (uint32_t) i * 0x9e3779b1u ^ salt; return x ^ (x >> 15); }

static int find_type(uint32_t bits, VkMemoryPropertyFlags want, VkMemoryPropertyFlags avoid)
{
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
        if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & want) == want && !(mp.memoryTypes[i].propertyFlags & avoid))
            return (int) i;
    return -1;
}

struct buf { VkBuffer b; VkDeviceMemory m; void *p; VkMemoryPropertyFlags flags; };

static int make(struct buf *o, VkDeviceSize size, VkMemoryPropertyFlags want, VkMemoryPropertyFlags prefer,
                VkMemoryPropertyFlags avoid)
{
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, size,
                              VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, 0, 0, NULL };
    memset(o, 0, sizeof *o);
    VkResult r;
    if ((r = vkCreateBuffer(dev, &bi, NULL, &o->b))) { o->b = VK_NULL_HANDLE; printf("INFO  vkCreateBuffer %d\n", r); return -1; }
    VkMemoryRequirements req; vkGetBufferMemoryRequirements(dev, o->b, &req);
    int t = find_type(req.memoryTypeBits, want | prefer, avoid);
    if (t < 0) t = find_type(req.memoryTypeBits, want, avoid);
    if (t < 0) return -2;
    o->flags = mp.memoryTypes[t].propertyFlags;
    VkMemoryAllocateInfo mai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, req.size, (uint32_t) t };
    if ((r = vkAllocateMemory(dev, &mai, NULL, &o->m))) {
        o->m = VK_NULL_HANDLE;
        printf("INFO  vkAllocateMemory %llu MiB type %d flags 0x%x: %d\n", (unsigned long long) (req.size >> 20), t, o->flags, r);
        return -3;
    }
    if ((r = vkBindBufferMemory(dev, o->b, o->m, 0))) { printf("INFO  vkBindBufferMemory %d\n", r); return -3; }
    if ((o->flags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) && (r = vkMapMemory(dev, o->m, 0, size, 0, &o->p))) {
        o->p = NULL; printf("INFO  vkMapMemory %d\n", r); return -4;
    }
    return 0;
}

static void drop(struct buf *o)
{
    if (o->p) vkUnmapMemory(dev, o->m);
    if (o->b) vkDestroyBuffer(dev, o->b, NULL);
    if (o->m) vkFreeMemory(dev, o->m, NULL);
    memset(o, 0, sizeof *o);
}

/* one copy src -> dst on queue q, timed submit -> fence */
static double copy_once(VkQueue q, VkCommandPool pool, VkBuffer src, VkBuffer dst, VkDeviceSize size, int to_host, int reps)
{
    vkResetCommandPool(dev, pool, 0);
    VkCommandBufferAllocateInfo cai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, pool, 0, 1 };
    VkCommandBuffer cmd; if (vkAllocateCommandBuffers(dev, &cai, &cmd)) return -1;
    VkCommandBufferBeginInfo cbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, 1, NULL };
    vkBeginCommandBuffer(cmd, &cbi);
    VkBufferCopy rg = { 0, 0, size };
    for (int k = 0; k < reps; k++) {   /* the same copy reps times, in order: each one rewrites dst after the last */
        if (k) {
            VkMemoryBarrier ww = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT };
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &ww, 0, NULL, 0, NULL);
        }
        vkCmdCopyBuffer(cmd, src, dst, 1, &rg);
    }
    if (to_host) {
        VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT };
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
    }
    vkEndCommandBuffer(cmd);
    VkFenceCreateInfo fci = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VkFence f; vkCreateFence(dev, &fci, NULL, &f);
    VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, 0, NULL, NULL, 1, &cmd, 0, NULL };
    double t0 = now_s();
    VkResult r = vkQueueSubmit(q, 1, &si, f);
    if (r) { printf("VKCOPY UNCERTAIN submit %d\n", r); fflush(stdout); _exit(3); }
    if ((r = vkWaitForFences(dev, 1, &f, VK_TRUE, 20000000000ull))) { printf("VKCOPY UNCERTAIN fence %d\n", r); fflush(stdout); _exit(3); }
    double t = now_s() - t0;
    vkDestroyFence(dev, f, NULL);
    return t;
}

#define REPS 16
static double median5(double *v) { for (int a = 1; a < 5; a++) for (int b = a; b > 0 && v[b - 1] > v[b]; b--) { double t = v[b]; v[b] = v[b - 1]; v[b - 1] = t; } return v[2]; }

static void run(const char *label, uint32_t fam, VkQueue q, uint32_t mib, uint32_t salt)
{
    VkDeviceSize size = (VkDeviceSize) mib << 20;
    struct buf vram, a, b;
    memset(&vram, 0, sizeof vram); memset(&a, 0, sizeof a); memset(&b, 0, sizeof b); /* drop() of an unmade one is a no-op */
    if (make(&vram, size, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) ||
        make(&a, size, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT, VK_MEMORY_PROPERTY_HOST_CACHED_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) ||
        make(&b, size, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT, VK_MEMORY_PROPERTY_HOST_CACHED_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) {
        printf("FAIL  %-9s %4u MiB: buffers\n", label, mib); failed++; drop(&vram); drop(&a); drop(&b); return;
    }
    uint32_t *pa = a.p, *pb = b.p;
    for (size_t i = 0; i < size / 4; i++) pa[i] = pat(i, salt), pb[i] = 0;
    VkCommandPoolCreateInfo pci = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, 0, fam };
    VkCommandPool pool; vkCreateCommandPool(dev, &pci, NULL, &pool);
    double on[5], off[5], onr[5], offr[5];
    for (int k = 0; k < 5; k++) on[k] = copy_once(q, pool, a.b, vram.b, size, 0, 1);
    for (int k = 0; k < 5; k++) off[k] = copy_once(q, pool, vram.b, b.b, size, 1, 1);
    for (int k = 0; k < 5; k++) onr[k] = copy_once(q, pool, a.b, vram.b, size, 0, REPS);
    for (int k = 0; k < 5; k++) offr[k] = copy_once(q, pool, vram.b, b.b, size, 1, REPS);
    if (!(b.flags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) {
        VkMappedMemoryRange mr = { VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE, NULL, b.m, 0, VK_WHOLE_SIZE };
        vkInvalidateMappedMemoryRanges(dev, 1, &mr);
    }
    size_t bad = (size_t) -1;
    for (size_t i = 0; i < size / 4; i++) if (pb[i] != pa[i]) { bad = i * 4; break; }
    double mon = median5(on), moff = median5(off), monr = median5(onr), moffr = median5(offr);
    int ok = bad == (size_t) -1 && mon > 0 && moff > 0 && monr > 0 && moffr > 0;
    printf("%s  %-9s %4u MiB: page-on %7.0f MiB/s  page-off %7.0f MiB/s  (host memory %s)%s\n", ok ? "PASS" : "FAIL", label,
           mib, mib / mon, mib / moff, (b.flags & VK_MEMORY_PROPERTY_HOST_CACHED_BIT) ? "cached" : "uncached",
           bad == (size_t) -1 ? "" : "  contenido distinto");
    /* one submit costs a fixed latency (fence/interrupt path) on top of the copy: the slope between 1 and REPS copies
       per submit is the engine's own rate, the intercept is that latency */
    if (ok) printf("INFO  %-9s %4u MiB x%d per submit: page-on %7.0f MiB/s  page-off %7.0f MiB/s  (slope); submit latency "
                   "%.2f / %.2f ms\n", label, mib, REPS, (REPS - 1) * mib / (monr - mon), (REPS - 1) * mib / (moffr - moff),
                   (mon - (monr - mon) / (REPS - 1)) * 1e3, (moff - (moffr - moff) / (REPS - 1)) * 1e3);
    if (!ok) failed++;
    vkDestroyCommandPool(dev, pool, NULL);
    drop(&vram); drop(&a); drop(&b);
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0); /* a crash inside the driver must not take the lines already printed with it */
    if (argc < 2) { fprintf(stderr, "usage: nvga_vkcopy <libnvg_vulkan.dylib> [MiB ...]\n"); return 2; }
    void *h = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!h) { printf("VKCOPY FAIL dlopen %s\n", dlerror()); return 2; }
    VkResult (*neg)(uint32_t *) = (VkResult (*)(uint32_t *)) dlsym(h, "vk_icdNegotiateLoaderICDInterfaceVersion");
    gipa = (PFN_icd_gipa) dlsym(h, "vk_icdGetInstanceProcAddr");
    if (!neg || !gipa) { printf("VKCOPY FAIL exports\n"); return 2; }
    uint32_t v = 5; VkResult r = neg(&v);
    if (r) { printf("VKCOPY FAIL negotiate %d\n", r); return 2; }
    VkInstance inst = VK_NULL_HANDLE;
    PFN_vkCreateInstance vkCreateInstance = (PFN_vkCreateInstance) gipa(NULL, "vkCreateInstance");
    VkApplicationInfo ai = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, "nvga-vkcopy", 1, "xnu-nvg", 1, VK_API_VERSION_1_3 };
    VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &ai, 0, NULL, 0, NULL };
    if (!vkCreateInstance || (r = vkCreateInstance(&ici, NULL, &inst)) || !inst) { printf("VKCOPY FAIL vkCreateInstance %d\n", r); return 2; }
    I(vkEnumeratePhysicalDevices) I(vkGetPhysicalDeviceProperties) I(vkGetPhysicalDeviceQueueFamilyProperties)
    I(vkGetPhysicalDeviceMemoryProperties) I(vkCreateDevice) I(vkGetDeviceProcAddr) I(vkDestroyInstance)
    uint32_t n = 1; VkPhysicalDevice pd;
    if (vkEnumeratePhysicalDevices(inst, &n, &pd) < 0 || n != 1) { printf("VKCOPY FAIL physical device\n"); return 2; }
    VkPhysicalDeviceProperties pp; vkGetPhysicalDeviceProperties(pd, &pp);
    if (pp.vendorID != 0x10de || pp.deviceID != 0x2d83) { printf("VKCOPY FAIL not the RTX 5050 (%04x:%04x)\n", pp.vendorID, pp.deviceID); return 2; }
    printf("device %s\n", pp.deviceName);
    vkGetPhysicalDeviceMemoryProperties(pd, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
        printf("memtype %u heap %u flags 0x%x (heap %llu MiB)\n", i, mp.memoryTypes[i].heapIndex, mp.memoryTypes[i].propertyFlags,
               (unsigned long long) (mp.memoryHeaps[mp.memoryTypes[i].heapIndex].size >> 20));
    uint32_t qn = 16; VkQueueFamilyProperties qf[16]; vkGetPhysicalDeviceQueueFamilyProperties(pd, &qn, qf);
    uint32_t gfx = UINT32_MAX, xfer = UINT32_MAX;
    for (uint32_t i = 0; i < qn; i++) {
        printf("queue family %u flags 0x%x count %u\n", i, qf[i].queueFlags, qf[i].queueCount);
        if (gfx == UINT32_MAX && (qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT)) gfx = i;
        if (xfer == UINT32_MAX && (qf[i].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) == 0 &&
            (qf[i].queueFlags & VK_QUEUE_TRANSFER_BIT)) xfer = i;
    }
    if (gfx == UINT32_MAX) { printf("VKCOPY FAIL no graphics family\n"); return 2; }
    float prio = 1;
    VkDeviceQueueCreateInfo qci[2] = { { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, gfx, 1, &prio },
                                       { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, xfer, 1, &prio } };
    VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, NULL, 0, xfer == UINT32_MAX ? 1 : 2, qci, 0, NULL, 0, NULL, NULL };
    if ((r = vkCreateDevice(pd, &dci, NULL, &dev)) || !dev) { printf("VKCOPY FAIL vkCreateDevice %d\n", r); return 2; }
    PFN_vkGetDeviceProcAddr gdpa = vkGetDeviceProcAddr;
    D(vkGetDeviceQueue) D(vkCreateBuffer) D(vkGetBufferMemoryRequirements) D(vkAllocateMemory) D(vkBindBufferMemory)
    D(vkMapMemory) D(vkCreateCommandPool) D(vkAllocateCommandBuffers) D(vkBeginCommandBuffer) D(vkEndCommandBuffer)
    D(vkCmdCopyBuffer) D(vkCmdPipelineBarrier) D(vkCreateFence) D(vkQueueSubmit) D(vkWaitForFences) D(vkResetFences)
    D(vkResetCommandPool) D(vkDestroyFence) D(vkDestroyCommandPool) D(vkUnmapMemory) D(vkFreeMemory) D(vkDestroyBuffer)
    D(vkDestroyDevice) D(vkInvalidateMappedMemoryRanges)
    (void) vkResetFences;
    VkQueue qg, qx = VK_NULL_HANDLE;
    vkGetDeviceQueue(dev, gfx, 0, &qg);
    if (xfer != UINT32_MAX) vkGetDeviceQueue(dev, xfer, 0, &qx);
    else printf("no transfer-only family: copy engine measured through the graphics family only\n");

    uint32_t sizes[8] = { 8, 40, 200 }; int ns = 3;
    if (argc > 2) { ns = 0; for (int i = 2; i < argc && ns < 8; i++) sizes[ns++] = (uint32_t) atoi(argv[i]); }
    for (int i = 0; i < ns; i++) {
        if (sizes[i] == 0 || sizes[i] > 1024) { printf("FAIL  size %u MiB out of range (1..1024)\n", sizes[i]); failed++; continue; }
        if (qx) run("transfer", xfer, qx, sizes[i], 0x4e47u + (uint32_t) i);
        run("graphics", gfx, qg, sizes[i], 0x4e48u + (uint32_t) i);
    }

    /* the BAR path from user space: CPU read of HOST_VISIBLE|DEVICE_LOCAL, if the driver offers it */
    struct buf bar;
    if (make(&bar, 8u << 20, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, 0) == 0) {
        volatile uint64_t *p = bar.p; uint64_t sum = 0;
        double t0 = now_s(); for (size_t i = 0; i < (8u << 20) / 8; i++) sum += p[i]; double t = now_s() - t0;
        printf("INFO  CPU read of HOST_VISIBLE|DEVICE_LOCAL (8 MiB): %.0f MiB/s (sum %llx)\n", 8 / t, (unsigned long long) sum);
        drop(&bar);
    } else {
        printf("INFO  no HOST_VISIBLE|DEVICE_LOCAL memory type for a buffer\n");
    }
    vkDestroyDevice(dev, NULL);
    vkDestroyInstance(inst, NULL);
    printf("VKCOPY %s: %d failed\n", failed ? "FAIL" : "PASS", failed);
    return failed ? 1 : 0;
}
