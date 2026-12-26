/* SPDX-License-Identifier: GPL-3.0-only */
/* recover_probe: what a device rebuild after a GPU fault (B5/M1) needs from the driver, measured on the GPU.
 *  - info: bufferDeviceAddressCaptureReplay, and whether buffer memory can be exported and imported as an opaque fd
 *  - rebuild: device 1 makes a host-visible and a device-local allocation (exportable, capture replay) with a buffer on
 *    each and writes them (CPU and GPU); device 2 imports both by fd at the same opaque capture address and checks the
 *    same GPU addresses, the same bytes, that a write through device 1's old mapping is seen by device 2, and that
 *    device 2's GPU writes at the preserved address; then device 1 is destroyed and device 2 still reads its memory
 *  - --fault: before the rebuild, device 1 runs one write to an unmapped GPU address (one Xid in this process only),
 *    and the export is made from the lost device: the real case
 * usage: recover_probe [--runtime PATH] [--fault]   (Linux: any Vulkan loader, no runtime)
 * Mac build: cc -arch x86_64 -std=gnu11 -O1 -I VULKAN_INCLUDE -I include metal/core/tools/recover_probe.c -o recover_probe */
#include <dlfcn.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <vulkan/vulkan_core.h>
#ifdef __APPLE__
#include "nvg_api.h"
#include "nvg_binding_abi.h"
#define RUNTIME_DEFAULT "/Library/GPUBundles/NVGMetal.bundle/Contents/MacOS/NVGMetal"
#endif

static const uint32_t spv[] = {
0x07230203, 0x00010600, 0x0008000b, 0x0000001d, 0x00000000, 0x00020011, 0x00000001, 0x00020011,
0x0000000b, 0x00020011, 0x000014e3, 0x0006000b, 0x00000001, 0x4c534c47, 0x6474732e, 0x3035342e,
0x00000000, 0x0003000e, 0x000014e4, 0x00000001, 0x0006000f, 0x00000005, 0x00000004, 0x6e69616d,
0x00000000, 0x0000000a, 0x00060010, 0x00000004, 0x00000011, 0x00000001, 0x00000001, 0x00000001,
0x00030003, 0x00000002, 0x000001cc, 0x00070004, 0x455f4c47, 0x625f5458, 0x65666675, 0x65725f72,
0x65726566, 0x0065636e, 0x000d0004, 0x455f4c47, 0x735f5458, 0x65646168, 0x78655f72, 0x63696c70,
0x615f7469, 0x68746972, 0x6974656d, 0x79745f63, 0x5f736570, 0x36746e69, 0x00000034, 0x00040005,
0x00000004, 0x6e69616d, 0x00000000, 0x00030005, 0x00000008, 0x00004350, 0x00050006, 0x00000008,
0x00000000, 0x72646461, 0x00000000, 0x00040006, 0x00000008, 0x00000001, 0x006c6176, 0x00030005,
0x0000000a, 0x00006370, 0x00030005, 0x00000012, 0x00000050, 0x00040006, 0x00000012, 0x00000000,
0x00000076, 0x00030047, 0x00000008, 0x00000002, 0x00050048, 0x00000008, 0x00000000, 0x00000023,
0x00000000, 0x00050048, 0x00000008, 0x00000001, 0x00000023, 0x00000008, 0x00040047, 0x00000011,
0x00000006, 0x00000004, 0x00030047, 0x00000012, 0x00000002, 0x00050048, 0x00000012, 0x00000000,
0x00000023, 0x00000000, 0x00020013, 0x00000002, 0x00030021, 0x00000003, 0x00000002, 0x00040015,
0x00000006, 0x00000040, 0x00000000, 0x00040015, 0x00000007, 0x00000020, 0x00000000, 0x0004001e,
0x00000008, 0x00000006, 0x00000007, 0x00040020, 0x00000009, 0x00000009, 0x00000008, 0x0004003b,
0x00000009, 0x0000000a, 0x00000009, 0x00040015, 0x0000000b, 0x00000020, 0x00000001, 0x0004002b,
0x0000000b, 0x0000000c, 0x00000000, 0x00040020, 0x0000000d, 0x00000009, 0x00000006, 0x00030027,
0x00000010, 0x000014e5, 0x0003001d, 0x00000011, 0x00000007, 0x0003001e, 0x00000012, 0x00000011,
0x00040020, 0x00000010, 0x000014e5, 0x00000012, 0x0004002b, 0x0000000b, 0x00000014, 0x00000001,
0x00040020, 0x00000015, 0x00000009, 0x00000007, 0x00040020, 0x00000018, 0x000014e5, 0x00000007,
0x00040017, 0x0000001a, 0x00000007, 0x00000003, 0x0004002b, 0x00000007, 0x0000001b, 0x00000001,
0x0006002c, 0x0000001a, 0x0000001c, 0x0000001b, 0x0000001b, 0x0000001b, 0x00050036, 0x00000002,
0x00000004, 0x00000000, 0x00000003, 0x000200f8, 0x00000005, 0x00050041, 0x0000000d, 0x0000000e,
0x0000000a, 0x0000000c, 0x0004003d, 0x00000006, 0x0000000f, 0x0000000e, 0x00040078, 0x00000010,
0x00000013, 0x0000000f, 0x00050041, 0x00000015, 0x00000016, 0x0000000a, 0x00000014, 0x0004003d,
0x00000007, 0x00000017, 0x00000016, 0x00060041, 0x00000018, 0x00000019, 0x00000013, 0x0000000c,
0x0000000c, 0x0005003e, 0x00000019, 0x00000017, 0x00000002, 0x00000004, 0x000100fd, 0x00010038

};


/* device 2's CPU mapping also at the address device 1's had (free again once device 1 freed its memory): the app's
 * contents pointer stays valid. 1 when the old address now shows the same pages. */
#ifdef __APPLE__
#include <mach/mach.h>
#include <sys/mman.h>
#include <mach/mach_vm.h>
static int (*cpu_rebind)(uint64_t, uint64_t, uint64_t);
static int (*cpu_unbind)(uint64_t, uint64_t);
static void region_info(void *p)
{
    mach_vm_address_t a = (mach_vm_address_t)(uintptr_t)p; mach_vm_size_t sz = 0;
    vm_region_basic_info_data_64_t bi; mach_msg_type_number_t cnt = VM_REGION_BASIC_INFO_COUNT_64; mach_port_t obj = MACH_PORT_NULL;
    kern_return_t kr = mach_vm_region(mach_task_self(), &a, &sz, VM_REGION_BASIC_INFO_64, (vm_region_info_t)&bi, &cnt, &obj);
    if (kr) printf("info region at %p: kr %d\n", p, kr);
    else printf("info region at %p: next 0x%llx+0x%llx prot %d/%d%s\n", p, (unsigned long long)a, (unsigned long long)sz,
                bi.protection, bi.max_protection, a > (mach_vm_address_t)(uintptr_t)p ? " (old address free)" : "");
}
static int remap_at(void *old, void *now, size_t size)
{
    region_info(old);
    printf("info old %p new %p%s\n", old, now, old == now ? " (same address)" : "");
    if (old == now) return 2;
    if (cpu_rebind) {
        int rc = cpu_rebind((uint64_t)(uintptr_t)old, (uint64_t)(uintptr_t)now, size);
        printf("info facade cpu_rebind: %d\n", rc);
        return !rc;
    }
    mach_vm_address_t at = (mach_vm_address_t)(uintptr_t)old;
    vm_prot_t cur = 0, max = 0;
    kern_return_t kr = mach_vm_remap(mach_task_self(), &at, size, 0, VM_FLAGS_FIXED, mach_task_self(),
                                     (mach_vm_address_t)(uintptr_t)now, FALSE, &cur, &max, VM_INHERIT_NONE);
    if (kr) printf("info mach_vm_remap at %p: kr %d\n", old, kr);
    return !kr && at == (mach_vm_address_t)(uintptr_t)old;
}
#else
#include <sys/mman.h>
static int remap_at(void *old, void *now, size_t size)
{
    (void)old; (void)now; (void)size;
    printf("info remap at the old address: macOS only\n");
    return -1;
}
#endif

static PFN_vkGetInstanceProcAddr gipa;
static VkInstance inst;
static VkPhysicalDevice phys;
static int fails;
#define CHECK(c, ...) do { int ok_ = (c); printf("%s ", ok_ ? "PASS" : "FAIL"); printf(__VA_ARGS__); printf("\n"); if (!ok_) fails++; } while (0)
#define IP(n) PFN_vk##n n = (PFN_vk##n)gipa(inst, "vk" #n)

struct dev {
    VkDevice d; VkQueue q; uint32_t fam;
    PFN_vkGetDeviceProcAddr gdpa;
    PFN_vkAllocateMemory AllocateMemory; PFN_vkFreeMemory FreeMemory; PFN_vkMapMemory MapMemory;
    PFN_vkCreateBuffer CreateBuffer; PFN_vkDestroyBuffer DestroyBuffer; PFN_vkBindBufferMemory BindBufferMemory;
    PFN_vkGetBufferMemoryRequirements GetBufferMemoryRequirements; PFN_vkGetBufferDeviceAddress GetBufferDeviceAddress;
    PFN_vkGetBufferOpaqueCaptureAddress GetBufferOpaqueCaptureAddress; PFN_vkGetDeviceMemoryOpaqueCaptureAddress GetDeviceMemoryOpaqueCaptureAddress;
    PFN_vkGetMemoryFdKHR GetMemoryFdKHR;
    PFN_vkCreateShaderModule CreateShaderModule; PFN_vkCreatePipelineLayout CreatePipelineLayout; PFN_vkCreateComputePipelines CreateComputePipelines;
    PFN_vkCreateCommandPool CreateCommandPool; PFN_vkAllocateCommandBuffers AllocateCommandBuffers; PFN_vkBeginCommandBuffer BeginCommandBuffer;
    PFN_vkEndCommandBuffer EndCommandBuffer; PFN_vkCmdBindPipeline CmdBindPipeline; PFN_vkCmdPushConstants CmdPushConstants;
    PFN_vkCmdDispatch CmdDispatch; PFN_vkCmdCopyBuffer CmdCopyBuffer; PFN_vkQueueSubmit QueueSubmit; PFN_vkQueueWaitIdle QueueWaitIdle;
    PFN_vkDestroyDevice DestroyDevice; PFN_vkCmdPipelineBarrier CmdPipelineBarrier;
    VkPipelineLayout pl; VkPipeline pipe; VkCommandPool pool;
};

static int make_dev(struct dev *v, int replay)
{
    memset(v, 0, sizeof *v);
    IP(GetPhysicalDeviceQueueFamilyProperties); IP(CreateDevice); IP(GetDeviceProcAddr);
    uint32_t nq = 0; GetPhysicalDeviceQueueFamilyProperties(phys, &nq, NULL);
    VkQueueFamilyProperties qp[16]; if (nq > 16) nq = 16; GetPhysicalDeviceQueueFamilyProperties(phys, &nq, qp);
    v->fam = UINT32_MAX;
    for (uint32_t i = 0; i < nq && v->fam == UINT32_MAX; i++) if (qp[i].queueFlags & VK_QUEUE_COMPUTE_BIT) v->fam = i;
    float pr = 1;
    VkDeviceQueueCreateInfo qci = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, v->fam, 1, &pr };
    VkPhysicalDeviceVulkan12Features f12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .bufferDeviceAddress = VK_TRUE,
                                             .bufferDeviceAddressCaptureReplay = replay ? VK_TRUE : VK_FALSE };
    VkPhysicalDeviceFeatures2 f2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &f12 };
    f2.features.shaderInt64 = VK_TRUE;
    const char *ext[] = { "VK_KHR_external_memory_fd" };
    VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &f2, 0, 1, &qci, 0, NULL, 1, ext, NULL };
    VkResult r = CreateDevice(phys, &dci, NULL, &v->d);
    if (r) { printf("vkCreateDevice: %d\n", r); return -1; }
    v->gdpa = GetDeviceProcAddr;
#define DP(n) v->n = (PFN_vk##n)v->gdpa(v->d, "vk" #n)
    DP(AllocateMemory); DP(FreeMemory); DP(MapMemory); DP(CreateBuffer); DP(DestroyBuffer); DP(BindBufferMemory);
    DP(GetBufferMemoryRequirements); DP(GetBufferDeviceAddress); DP(GetBufferOpaqueCaptureAddress); DP(GetDeviceMemoryOpaqueCaptureAddress);
    DP(GetMemoryFdKHR); DP(CreateShaderModule); DP(CreatePipelineLayout); DP(CreateComputePipelines); DP(CreateCommandPool);
    DP(AllocateCommandBuffers); DP(BeginCommandBuffer); DP(EndCommandBuffer); DP(CmdBindPipeline); DP(CmdPushConstants); DP(CmdDispatch);
    DP(CmdCopyBuffer); DP(QueueSubmit); DP(QueueWaitIdle); DP(DestroyDevice); DP(CmdPipelineBarrier);
    PFN_vkGetDeviceQueue gq = (PFN_vkGetDeviceQueue)v->gdpa(v->d, "vkGetDeviceQueue");
    gq(v->d, v->fam, 0, &v->q);
    VkShaderModuleCreateInfo sci = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof spv, spv };
    VkShaderModule sm; if ((r = v->CreateShaderModule(v->d, &sci, NULL, &sm))) { printf("shader module %d\n", r); return -1; }
    VkPushConstantRange pc = { VK_SHADER_STAGE_COMPUTE_BIT, 0, 16 };
    VkPipelineLayoutCreateInfo pli = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, 0, NULL, 1, &pc };
    if ((r = v->CreatePipelineLayout(v->d, &pli, NULL, &v->pl))) return -1;
    VkComputePipelineCreateInfo cpi = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, NULL, 0,
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_COMPUTE_BIT, sm, "main", NULL }, v->pl, VK_NULL_HANDLE, 0 };
    if ((r = v->CreateComputePipelines(v->d, VK_NULL_HANDLE, 1, &cpi, NULL, &v->pipe))) { printf("pipeline %d\n", r); return -1; }
    VkCommandPoolCreateInfo cp = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, 0, v->fam };
    return v->CreateCommandPool(v->d, &cp, NULL, &v->pool) ? -1 : 0;
}

static int mem_type(int host)
{
    IP(GetPhysicalDeviceMemoryProperties);
    VkPhysicalDeviceMemoryProperties mp; GetPhysicalDeviceMemoryProperties(phys, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++) {
        VkMemoryPropertyFlags f = mp.memoryTypes[i].propertyFlags;
        if (host == 1 ? (f & (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)) == (VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)
            : host == 2 ? (f & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) != 0
            : (f & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) && !(f & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)) return (int)i;
    }
    return -1;
}

#define BUF_USAGE (VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT)
#define SIZE (1u << 20)
struct res { VkDeviceMemory m; VkBuffer b; VkDeviceAddress a; uint64_t mcap, bcap; uint32_t *map; };

/* fd >= 0: import it; mcap/bcap != 0: at those capture addresses */
static VkResult make_res(struct dev *v, int type, int replay, int fd, uint64_t mcap, uint64_t bcap, struct res *o)
{
    memset(o, 0, sizeof *o);
    VkBufferOpaqueCaptureAddressCreateInfo bca = { VK_STRUCTURE_TYPE_BUFFER_OPAQUE_CAPTURE_ADDRESS_CREATE_INFO, NULL, bcap };
    VkExternalMemoryBufferCreateInfo ebi = { VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO, bcap ? &bca : NULL, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, &ebi, replay ? VK_BUFFER_CREATE_DEVICE_ADDRESS_CAPTURE_REPLAY_BIT : 0, SIZE, BUF_USAGE,
                              VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
    VkResult r = v->CreateBuffer(v->d, &bi, NULL, &o->b); if (r) return r;
    VkMemoryRequirements mr; v->GetBufferMemoryRequirements(v->d, o->b, &mr);
    VkMemoryOpaqueCaptureAddressAllocateInfo mca = { VK_STRUCTURE_TYPE_MEMORY_OPAQUE_CAPTURE_ADDRESS_ALLOCATE_INFO, NULL, mcap };
    VkMemoryAllocateFlagsInfo fl = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, mcap ? &mca : NULL,
                                     VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT | (replay ? VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_CAPTURE_REPLAY_BIT : 0), 0 };
    VkExportMemoryAllocateInfo ex = { VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO, &fl, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
    VkImportMemoryFdInfoKHR im = { VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR, &fl, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT, fd };
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, fd >= 0 ? (void *)&im : (void *)&ex, mr.size, (uint32_t)type };
    if (!(mr.memoryTypeBits >> type & 1)) return VK_ERROR_FEATURE_NOT_PRESENT;
    if ((r = v->AllocateMemory(v->d, &ai, NULL, &o->m))) return r;
    if ((r = v->BindBufferMemory(v->d, o->b, o->m, 0))) return r;
    VkBufferDeviceAddressInfo bai = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, o->b };
    o->a = v->GetBufferDeviceAddress(v->d, &bai);
    if (replay) {
        o->bcap = v->GetBufferOpaqueCaptureAddress(v->d, &bai);
        VkDeviceMemoryOpaqueCaptureAddressInfo mi = { VK_STRUCTURE_TYPE_DEVICE_MEMORY_OPAQUE_CAPTURE_ADDRESS_INFO, NULL, o->m };
        o->mcap = v->GetDeviceMemoryOpaqueCaptureAddress(v->d, &mi);
    }
    if (type == mem_type(1) && !o->map) { void *p = NULL; if ((r = v->MapMemory(v->d, o->m, 0, VK_WHOLE_SIZE, 0, &p))) return r; o->map = p; }
    return VK_SUCCESS;
}

/* one write of val at addr on the GPU, then (copy_src) a copy of 2048 bytes from copy_src to copy_dst; the result of the wait */
static VkResult gpu_write(struct dev *v, uint64_t addr, uint32_t val, VkBuffer copy_src, VkBuffer copy_dst, VkDeviceSize dst_off)
{
    VkCommandBufferAllocateInfo ai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, v->pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1 };
    VkCommandBuffer cb; VkResult r = v->AllocateCommandBuffers(v->d, &ai, &cb); if (r) return r;
    VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, NULL };
    v->BeginCommandBuffer(cb, &bi);
    if (addr) {
        struct { uint64_t a; uint32_t val, pad; } pc = { addr, val, 0 };
        v->CmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, v->pipe);
        v->CmdPushConstants(cb, v->pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, 16, &pc);
        v->CmdDispatch(cb, 1, 1, 1);
    }
    if (copy_src) {
        VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT };
        v->CmdPipelineBarrier(cb, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
        VkBufferCopy c = { 0, dst_off, 2048 };
        v->CmdCopyBuffer(cb, copy_src, copy_dst, 1, &c);
    }
    v->EndCommandBuffer(cb);
    VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, 0, NULL, NULL, 1, &cb, 0, NULL };
    if ((r = v->QueueSubmit(v->q, 1, &si, VK_NULL_HANDLE))) return r;
    return v->QueueWaitIdle(v->q);
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    int fault = 0; const char *rtp = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--fault")) fault = 1;
        else if (!strcmp(argv[i], "--runtime") && i + 1 < argc) rtp = argv[++i];
    }
#ifdef __APPLE__
    void *h = dlopen(rtp ? rtp : RUNTIME_DEFAULT, RTLD_NOW | RTLD_LOCAL);
    if (!h) { printf("dlopen: %s\n", dlerror()); return 1; }
    nvg_result (*open_fn)(const nvg_runtime_open_info *, nvg_runtime **) = (nvg_result (*)(const nvg_runtime_open_info *, nvg_runtime **))dlsym(h, "nvg_runtime_open");
    nvg_result (*vk_fn)(nvg_runtime *, nvg_vk_entry *) = (nvg_result (*)(nvg_runtime *, nvg_vk_entry *))dlsym(h, "nvg_runtime_vk");
    if (!open_fn || !vk_fn) { printf("no nvg_runtime_* exports\n"); return 1; }
    nvg_runtime *rt = NULL;
    nvg_runtime_open_info oi = { { NVG_STRUCT_RUNTIME_OPEN_INFO, sizeof oi }, NVG_API_VERSION, NVG_BINDING_ABI_VERSION, 0, 0, "recover-probe" };
    if (open_fn(&oi, &rt)) { printf("nvg_runtime_open failed\n"); return 1; }
    nvg_vk_entry ve = { { NVG_STRUCT_VK_ENTRY, sizeof ve }, 0, 0, NULL };
    if (vk_fn(rt, &ve) || !ve.get_instance_proc_addr) { printf("nvg_runtime_vk failed\n"); return 1; }
    gipa = (PFN_vkGetInstanceProcAddr)(void *)ve.get_instance_proc_addr;
    nvg_result (*rb_fn)(nvg_runtime *, nvg_rebuild_entry *) = (nvg_result (*)(nvg_runtime *, nvg_rebuild_entry *))dlsym(h, "nvg_runtime_rebuild");
    nvg_rebuild_entry rb = { { NVG_STRUCT_REBUILD_ENTRY, sizeof rb }, NULL, NULL };
    if (rb_fn && !rb_fn(rt, &rb)) { cpu_rebind = rb.cpu_rebind; cpu_unbind = rb.cpu_unbind; }
    printf("info facade rebuild entry: %s\n", cpu_rebind ? "yes" : "no");
#else
    (void)rtp;
    void *h = dlopen("libvulkan.so.1", RTLD_NOW);
    if (!h) { printf("no libvulkan\n"); return 1; }
    gipa = (PFN_vkGetInstanceProcAddr)dlsym(h, "vkGetInstanceProcAddr");
#endif
    PFN_vkCreateInstance CreateInstance = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
    VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, "recover-probe", 1, "nvg", 1, VK_API_VERSION_1_3 };
    VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &app, 0, NULL, 0, NULL };
    if (CreateInstance(&ici, NULL, &inst)) { printf("vkCreateInstance failed\n"); return 1; }
    IP(EnumeratePhysicalDevices); IP(GetPhysicalDeviceProperties); IP(GetPhysicalDeviceFeatures2); IP(GetPhysicalDeviceExternalBufferProperties);
    uint32_t np = 1; EnumeratePhysicalDevices(inst, &np, &phys);
    if (!np) { printf("no physical device\n"); return 1; }
    VkPhysicalDeviceProperties pp; GetPhysicalDeviceProperties(phys, &pp);
    printf("device %s driver 0x%x api 0x%x\n", pp.deviceName, pp.driverVersion, pp.apiVersion);
    VkPhysicalDeviceVulkan12Features f12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
    VkPhysicalDeviceFeatures2 f2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &f12 };
    GetPhysicalDeviceFeatures2(phys, &f2);
    int replay = f12.bufferDeviceAddressCaptureReplay;
    printf("info bufferDeviceAddress %u captureReplay %u\n", f12.bufferDeviceAddress, f12.bufferDeviceAddressCaptureReplay);
    VkPhysicalDeviceExternalBufferInfo ebi = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_BUFFER_INFO, NULL, 0, BUF_USAGE, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
    VkExternalBufferProperties ebp = { .sType = VK_STRUCTURE_TYPE_EXTERNAL_BUFFER_PROPERTIES };
    GetPhysicalDeviceExternalBufferProperties(phys, &ebi, &ebp);
    printf("info opaque fd buffer features 0x%x\n", ebp.externalMemoryProperties.externalMemoryFeatures);
    CHECK((ebp.externalMemoryProperties.externalMemoryFeatures & 6) == 6, "buffer memory exportable and importable as opaque fd");
    int th = mem_type(1), tp = mem_type(0);
    if (tp < 0) tp = mem_type(2);   /* no device-local-only type (a CPU implementation): any device-local one */
    printf("info types host %d private %d\n", th, tp);

    struct dev v1, v2;
    if (make_dev(&v1, replay)) { printf("FAIL device 1\n"); return 1; }
    struct res h1, p1;
    VkResult r = make_res(&v1, th, replay, -1, 0, 0, &h1);
    CHECK(!r, "device 1 host-visible exportable allocation (%d)", r);
    r = make_res(&v1, tp, replay, -1, 0, 0, &p1);
    CHECK(!r, "device 1 device-local exportable allocation (%d)", r);
    if (fails) return 1;
    for (uint32_t i = 0; i < 256; i++) h1.map[i] = 0xa5000000u | i;
    r = gpu_write(&v1, p1.a + 64, 0x1234abcdu, VK_NULL_HANDLE, VK_NULL_HANDLE, 0);
    CHECK(!r, "device 1 GPU write into the device-local buffer (%d)", r);
    printf("info device 1 addresses host 0x%llx private 0x%llx\n", (unsigned long long)h1.a, (unsigned long long)p1.a);
    if (fault) {
        r = gpu_write(&v1, 0xdead00000000ull, 1, VK_NULL_HANDLE, VK_NULL_HANDLE, 0);
        printf("info device 1 write to an unmapped address: %d\n", r);
        CHECK(r == VK_ERROR_DEVICE_LOST, "the fault lost device 1 (%d)", r);
        r = gpu_write(&v1, p1.a, 1, VK_NULL_HANDLE, VK_NULL_HANDLE, 0);
        CHECK(r != VK_SUCCESS, "device 1 stays lost afterwards (%d)", r);
    }
    int fh = -1, fp = -1;
    VkMemoryGetFdInfoKHR gi = { VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR, NULL, h1.m, VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT };
    r = v1.GetMemoryFdKHR(v1.d, &gi, &fh); CHECK(!r && fh >= 0, "export of the host-visible memory%s (%d)", fault ? " from the lost device" : "", r);
    gi.memory = p1.m;
    r = v1.GetMemoryFdKHR(v1.d, &gi, &fp); CHECK(!r && fp >= 0, "export of the device-local memory%s (%d)", fault ? " from the lost device" : "", r);
    if (fh < 0 || fp < 0) return 1;
    /* the rebuild's order: device 1 goes entirely (its VA reservations with it, so the captured addresses are free), the
     * fds keep the pages, device 2 imports them at the captured addresses and its CPU mapping is put where device 1's was */
    uint32_t *old_map = h1.map;
    PFN_vkDestroyPipeline DestroyPipeline = (PFN_vkDestroyPipeline)v1.gdpa(v1.d, "vkDestroyPipeline");
    PFN_vkDestroyPipelineLayout DestroyPipelineLayout = (PFN_vkDestroyPipelineLayout)v1.gdpa(v1.d, "vkDestroyPipelineLayout");
    PFN_vkDestroyCommandPool DestroyCommandPool = (PFN_vkDestroyCommandPool)v1.gdpa(v1.d, "vkDestroyCommandPool");
    v1.DestroyBuffer(v1.d, h1.b, NULL); v1.DestroyBuffer(v1.d, p1.b, NULL);
    v1.FreeMemory(v1.d, h1.m, NULL); v1.FreeMemory(v1.d, p1.m, NULL);
    DestroyPipeline(v1.d, v1.pipe, NULL); DestroyPipelineLayout(v1.d, v1.pl, NULL); DestroyCommandPool(v1.d, v1.pool, NULL);
    v1.DestroyDevice(v1.d, NULL);
    printf("info device 1 destroyed%s\n", fault ? " (lost)" : "");
#ifdef __APPLE__
    /* keep device 2's mapping off the old address, so the alias path of cpu_rebind is what is measured */
    void *hold = mmap((void *)h1.map, SIZE, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
    printf("info old address held for the rebuild: %s\n", hold == (void *)h1.map ? "yes" : "no");
    if (hold != MAP_FAILED && hold != (void *)h1.map) { munmap(hold, SIZE); hold = MAP_FAILED; }
#endif
    if (make_dev(&v2, replay)) { printf("FAIL device 2\n"); return 1; }
    struct res h2, p2;
    VkResult rh = make_res(&v2, th, replay, fh, h1.mcap, h1.bcap, &h2); CHECK(!rh, "device 2 imports the host-visible memory (%d)", rh);
    r = make_res(&v2, tp, replay, fp, p1.mcap, p1.bcap, &p2); CHECK(!r, "device 2 imports the device-local memory (%d)", r);
    if (r || rh || !h2.map) { printf("recover_probe: %d failed: FAIL\n", fails); return 1; }
    if (!replay) printf("info no capture replay: GPU addresses not kept\n");
    else CHECK(h2.a == h1.a && p2.a == p1.a, "same GPU addresses on device 2 (host 0x%llx/0x%llx, private 0x%llx/0x%llx)%s",
          (unsigned long long)h1.a, (unsigned long long)h2.a, (unsigned long long)p1.a, (unsigned long long)p2.a, replay ? "" : " [no capture replay]");
    int same = 1; for (uint32_t i = 0; i < 256; i++) same &= h2.map[i] == (0xa5000000u | i);
    CHECK(same, "device 2 maps the bytes device 1's CPU wrote");
#ifdef __APPLE__
    if (hold != MAP_FAILED) munmap(hold, SIZE);
#endif
    int at_old = remap_at(old_map, h2.map, SIZE);
    if (at_old >= 0) CHECK(at_old > 0, "device 2's mapping is also at device 1's old CPU address %p", (void *)old_map);
    if (at_old > 0) {
        CHECK(old_map[1] == (0xa5000000u | 1), "the old address reads the bytes");
        old_map[300] = 0x77777777u;
        CHECK(h2.map[300] == 0x77777777u, "a write through the old address is seen through device 2's mapping");
    }
    r = gpu_write(&v2, p2.a + 1024, 0x5678u, p2.b, h2.b, 2048);
    CHECK(!r, "device 2 GPU write and copy (%d)", r);
    CHECK(h2.map[512 + 16] == 0x1234abcdu, "device-local bytes device 1's GPU wrote survive the rebuild (0x%x)", h2.map[512 + 16]);
    CHECK(h2.map[512 + 256] == 0x5678u, "device 2's GPU wrote at the preserved address (0x%x)", h2.map[512 + 256]);
    if (at_old > 0) CHECK(old_map[512 + 256] == 0x5678u, "the old address sees device 2's GPU write (0x%x)", old_map[512 + 256]);
#ifdef __APPLE__
    if (at_old == 1 && cpu_unbind) { int u = cpu_unbind((uint64_t)(uintptr_t)old_map, SIZE); CHECK(!u, "the old address alias ends (%d)", u); }
#endif
    printf("recover_probe: %d failed: %s\n", fails, fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
}
