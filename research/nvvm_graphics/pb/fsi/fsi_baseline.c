/* fsi_baseline (S6, 15-dic): does NVIDIA's own driver serialize a pixel-ordered fragment shader interlock on this
 * stack? NVGMetal's rog probe (a [[raster_order_group]] read-modify-write by 8 overlapping instances) loses
 * increments although its NVuc and S3 state match the driver's (ronda 24: ticket at c[0][0x32f0], REDG, +0x018=1).
 * This probe takes NVGMetal out: plain Vulkan from SPIR-V (VK_EXT_fragment_shader_interlock), the driver compiles.
 *   img_fsi / buf_fsi     interlocked +1 on an R32_UINT storage image / a buffer by device address: 8 when ordered
 *   img_fsic / buf_fsic   the same with `coherent` (without it a store may stay in a non-coherent L1 across SMs)
 *   img_plain / buf_plain the same without the interlock (control: the race the probe must be able to see)
 * Each case runs ROUNDS times with INST instances of a fullscreen triangle into 64x64; prints
 *   FSI <case> round <r>: <bad> of 4096 pixels not <INST> (first <v>)
 * and FSI PASS when the coherent cases are exact every round (non-coherent ones and the controls only report).
 * usage: fsi_baseline <ICD dylib> [INST] [ROUNDS]   (NVG_PB_ANY_DEVICE=1: any device, for the cloud self-test) */
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "fsi_spv.h"

#define W 64u
#define H 64u
#define FAIL(...) do { printf("FSI FAIL " __VA_ARGS__); printf("\n"); return 2; } while (0)
typedef PFN_vkVoidFunction (*PFN_icd_gipa)(VkInstance, const char *);

static PFN_vkGetDeviceProcAddr gdpa;
static VkDevice dev;
#define D(n) PFN_vk##n n = (PFN_vk##n)gdpa(dev, "vk" #n); if (!n) FAIL("missing vk" #n);

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    const char *lib = argc > 1 ? argv[1] : "build/libnvg_vulkan.dylib";
    uint32_t inst_n = argc > 2 ? (uint32_t)atoi(argv[2]) : 8, rounds = argc > 3 ? (uint32_t)atoi(argv[3]) : 4;
    /* argv[4] = "vram": the buf_* buffer in DEVICE_LOCAL|HOST_VISIBLE|HOST_COHERENT memory (BAR1) instead of system memory */
    const uint32_t want_sb = argc > 4 && !strcmp(argv[4], "vram") ? 7u : 6u;
    int any = getenv("NVG_PB_ANY_DEVICE") && atoi(getenv("NVG_PB_ANY_DEVICE"));
    void *h = dlopen(lib, RTLD_NOW | RTLD_LOCAL);
    if (!h) FAIL("dlopen %s", dlerror());
    VkResult (*neg)(uint32_t *) = (VkResult (*)(uint32_t *))dlsym(h, "vk_icdNegotiateLoaderICDInterfaceVersion");
    PFN_icd_gipa gipa = (PFN_icd_gipa)dlsym(h, "vk_icdGetInstanceProcAddr");
    if (!neg || !gipa) FAIL("exports");
    uint32_t v = 5; VkResult r;
    if ((r = neg(&v))) FAIL("negotiate %d", r);
    PFN_vkCreateInstance CreateInstance = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
    VkApplicationInfo ai = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, "xnu-nvg-fsi", 1, "xnu-nvg", 1, VK_API_VERSION_1_3 };
    VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &ai, 0, NULL, 0, NULL };
    VkInstance inst;
    if (!CreateInstance || (r = CreateInstance(&ici, NULL, &inst))) FAIL("vkCreateInstance %d", r);
#define I(n) PFN_vk##n n = (PFN_vk##n)gipa(inst, "vk" #n); if (!n) FAIL("missing vk" #n);
    I(EnumeratePhysicalDevices) I(GetPhysicalDeviceProperties2) I(GetPhysicalDeviceFeatures2) I(GetPhysicalDeviceQueueFamilyProperties)
    I(GetPhysicalDeviceMemoryProperties) I(CreateDevice) I(GetDeviceProcAddr)
    gdpa = GetDeviceProcAddr;
    uint32_t n = 1; VkPhysicalDevice pd;
    if ((r = EnumeratePhysicalDevices(inst, &n, &pd)) < 0 || !n) FAIL("no physical device");
    VkPhysicalDeviceDriverProperties drv = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES };
    VkPhysicalDeviceProperties2 p2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &drv };
    GetPhysicalDeviceProperties2(pd, &p2);
    printf("FSI device=%s driver=%s (%s)\n", p2.properties.deviceName, drv.driverName, drv.driverInfo);
    if (drv.driverID != VK_DRIVER_ID_NVIDIA_PROPRIETARY && !any) FAIL("not the proprietary NVIDIA driver");
    VkPhysicalDeviceFragmentShaderInterlockFeaturesEXT fi = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADER_INTERLOCK_FEATURES_EXT };
    VkPhysicalDeviceVulkan12Features f12 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &fi };
    VkPhysicalDeviceFeatures2 f2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &f12 };
    GetPhysicalDeviceFeatures2(pd, &f2);
    printf("FSI features pixelInterlock=%u bufferDeviceAddress=%u fragmentStoresAndAtomics=%u\n",
           fi.fragmentShaderPixelInterlock, f12.bufferDeviceAddress, f2.features.fragmentStoresAndAtomics);
    if (!fi.fragmentShaderPixelInterlock || !f12.bufferDeviceAddress || !f2.features.fragmentStoresAndAtomics) FAIL("features");
    VkPhysicalDeviceFragmentShaderInterlockFeaturesEXT fi_on = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADER_INTERLOCK_FEATURES_EXT,
                                                                 NULL, VK_FALSE, VK_TRUE, VK_FALSE };
    VkPhysicalDeviceVulkan12Features f12_on = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &fi_on };
    f12_on.bufferDeviceAddress = VK_TRUE;
    VkPhysicalDeviceFeatures2 f2_on = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &f12_on };
    f2_on.features.fragmentStoresAndAtomics = VK_TRUE;
    uint32_t qn = 8; VkQueueFamilyProperties qf[8]; GetPhysicalDeviceQueueFamilyProperties(pd, &qn, qf);
    uint32_t fam = UINT32_MAX; for (uint32_t i = 0; i < qn; i++) if (qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) { fam = i; break; }
    if (fam == UINT32_MAX) FAIL("no graphics family");
    float prio = 1; VkDeviceQueueCreateInfo qci = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, fam, 1, &prio };
    const char *ext[] = { "VK_EXT_fragment_shader_interlock" };
    VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &f2_on, 0, 1, &qci, 0, NULL, 1, ext, NULL };
    if ((r = CreateDevice(pd, &dci, NULL, &dev))) FAIL("vkCreateDevice %d", r);
    D(GetDeviceQueue) D(CreateBuffer) D(GetBufferMemoryRequirements) D(AllocateMemory) D(BindBufferMemory) D(MapMemory)
    D(CreateImage) D(GetImageMemoryRequirements) D(BindImageMemory) D(CreateImageView) D(CreateRenderPass) D(CreateFramebuffer)
    D(CreateDescriptorSetLayout) D(CreateDescriptorPool) D(AllocateDescriptorSets) D(UpdateDescriptorSets) D(CreatePipelineLayout)
    D(CreateShaderModule) D(CreateGraphicsPipelines) D(CreateCommandPool) D(AllocateCommandBuffers) D(BeginCommandBuffer)
    D(EndCommandBuffer) D(CmdPipelineBarrier) D(CmdClearColorImage) D(CmdFillBuffer) D(CmdBeginRenderPass) D(CmdEndRenderPass)
    D(CmdBindPipeline) D(CmdBindDescriptorSets) D(CmdPushConstants) D(CmdDraw) D(CmdCopyImageToBuffer) D(CreateFence)
    D(WaitForFences) D(ResetFences) D(QueueSubmit) D(ResetCommandBuffer) D(GetBufferDeviceAddress) D(DeviceWaitIdle)
    VkQueue q; GetDeviceQueue(dev, fam, 0, &q);
    VkPhysicalDeviceMemoryProperties mp; GetPhysicalDeviceMemoryProperties(pd, &mp);

    /* host-visible buffers: rb (readback of the image), sb (the buffer the buf_* fragments add to, by address) */
    VkBuffer bufs[2]; uint32_t *ptr[2];
    for (int i = 0; i < 2; i++) {
        VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, W * H * 4,
            VK_BUFFER_USAGE_TRANSFER_DST_BIT | (i ? VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT : 0), 0, 0, NULL };
        if (CreateBuffer(dev, &bi, NULL, &bufs[i])) FAIL("buffer");
        VkMemoryRequirements req; GetBufferMemoryRequirements(dev, bufs[i], &req);
        uint32_t mt = UINT32_MAX;
        for (uint32_t t = 0; t < mp.memoryTypeCount; t++)
            if ((req.memoryTypeBits & (1u << t)) && (mp.memoryTypes[t].propertyFlags & (i ? want_sb : 6u)) == (i ? want_sb : 6u)) { mt = t; break; }
        if (i && mt != UINT32_MAX) printf("FSI sb memory type %u flags 0x%x heap %u\n", mt, mp.memoryTypes[mt].propertyFlags, mp.memoryTypes[mt].heapIndex);
        VkMemoryAllocateFlagsInfo fl = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, NULL, VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT, 0 };
        VkMemoryAllocateInfo mai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, i ? &fl : NULL, req.size, mt };
        VkDeviceMemory m;
        if (mt == UINT32_MAX || AllocateMemory(dev, &mai, NULL, &m) || BindBufferMemory(dev, bufs[i], m, 0) ||
            MapMemory(dev, m, 0, W * H * 4, 0, (void **)&ptr[i])) FAIL("buffer memory");
    }
    VkBufferDeviceAddressInfo bda = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, bufs[1] };
    VkDeviceAddress sb_addr = GetBufferDeviceAddress(dev, &bda);

    VkImageCreateInfo ii = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, NULL, 0, VK_IMAGE_TYPE_2D, VK_FORMAT_R32_UINT, { W, H, 1 }, 1, 1,
        VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL,
        VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, 0, 0, NULL, VK_IMAGE_LAYOUT_UNDEFINED };
    VkImage img; if (CreateImage(dev, &ii, NULL, &img)) FAIL("image");
    VkMemoryRequirements ireq; GetImageMemoryRequirements(dev, img, &ireq);
    uint32_t it = UINT32_MAX;
    for (uint32_t t = 0; t < mp.memoryTypeCount; t++)
        if ((ireq.memoryTypeBits & (1u << t)) && (mp.memoryTypes[t].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) { it = t; break; }
    VkMemoryAllocateInfo iai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, ireq.size, it };
    VkDeviceMemory imem;
    if (it == UINT32_MAX || AllocateMemory(dev, &iai, NULL, &imem) || BindImageMemory(dev, img, imem, 0)) FAIL("image memory");
    VkImageViewCreateInfo ivci = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, NULL, 0, img, VK_IMAGE_VIEW_TYPE_2D, VK_FORMAT_R32_UINT,
        { 0 }, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    VkImageView iv; if (CreateImageView(dev, &ivci, NULL, &iv)) FAIL("image view");

    /* a render pass with no attachments: the fragments only write memory */
    VkSubpassDescription sd = { 0, VK_PIPELINE_BIND_POINT_GRAPHICS, 0, NULL, 0, NULL, NULL, NULL, 0, NULL };
    VkRenderPassCreateInfo rpci = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, NULL, 0, 0, NULL, 1, &sd, 0, NULL };
    VkRenderPass rp; if (CreateRenderPass(dev, &rpci, NULL, &rp)) FAIL("render pass");
    VkFramebufferCreateInfo fbci = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, NULL, 0, rp, 0, NULL, W, H, 1 };
    VkFramebuffer fb; if (CreateFramebuffer(dev, &fbci, NULL, &fb)) FAIL("framebuffer");
    VkDescriptorSetLayoutBinding lb = { 0, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL };
    VkDescriptorSetLayoutCreateInfo slci = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, 1, &lb };
    VkDescriptorSetLayout sl; if (CreateDescriptorSetLayout(dev, &slci, NULL, &sl)) FAIL("set layout");
    VkDescriptorPoolSize ps = { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1 };
    VkDescriptorPoolCreateInfo dpci = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, NULL, 0, 1, 1, &ps };
    VkDescriptorPool dp; if (CreateDescriptorPool(dev, &dpci, NULL, &dp)) FAIL("descriptor pool");
    VkDescriptorSetAllocateInfo dsai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, NULL, dp, 1, &sl };
    VkDescriptorSet ds; if (AllocateDescriptorSets(dev, &dsai, &ds)) FAIL("descriptor set");
    VkDescriptorImageInfo dii = { VK_NULL_HANDLE, iv, VK_IMAGE_LAYOUT_GENERAL };
    VkWriteDescriptorSet wds = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, ds, 0, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &dii, NULL, NULL };
    UpdateDescriptorSets(dev, 1, &wds, 0, NULL);
    VkPushConstantRange pcr = { VK_SHADER_STAGE_FRAGMENT_BIT, 0, 8 };
    VkPipelineLayoutCreateInfo plci = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, 1, &sl, 1, &pcr };
    VkPipelineLayout pl; if (CreatePipelineLayout(dev, &plci, NULL, &pl)) FAIL("pipeline layout");

    VkShaderModuleCreateInfo smv = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof fsi_vert_spv, fsi_vert_spv };
    VkShaderModule vm; if (CreateShaderModule(dev, &smv, NULL, &vm)) FAIL("vertex module");
    struct { const char *name; const uint32_t *spv; size_t size; int img, fsi; } cs[] = {
        { "img_fsi", img_fsi_spv, sizeof img_fsi_spv, 1, 1 }, { "buf_fsi", buf_fsi_spv, sizeof buf_fsi_spv, 0, 1 },
        /* same with `coherent`: without it the store may sit in a non-coherent L1, the next fragment on another SM reads stale */
        { "img_fsic", img_fsic_spv, sizeof img_fsic_spv, 1, 2 }, { "buf_fsic", buf_fsic_spv, sizeof buf_fsic_spv, 0, 2 },
        { "img_plain", img_plain_spv, sizeof img_plain_spv, 1, 0 }, { "buf_plain", buf_plain_spv, sizeof buf_plain_spv, 0, 0 } };
    VkCommandPoolCreateInfo cpci = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, fam };
    VkCommandPool pool; if (CreateCommandPool(dev, &cpci, NULL, &pool)) FAIL("command pool");
    VkCommandBufferAllocateInfo cai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, pool, 0, 1 };
    VkCommandBuffer cmd; if (AllocateCommandBuffers(dev, &cai, &cmd)) FAIL("command buffer");
    VkFenceCreateInfo fci = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VkFence fence; if (CreateFence(dev, &fci, NULL, &fence)) FAIL("fence");
    int bad_fsi = 0;
    for (unsigned k = 0; k < sizeof cs / sizeof cs[0]; k++) {
        VkShaderModuleCreateInfo smf = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, cs[k].size, cs[k].spv };
        VkShaderModule fm; if (CreateShaderModule(dev, &smf, NULL, &fm)) FAIL("%s module", cs[k].name);
        VkPipelineShaderStageCreateInfo st[2] = {
            { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_VERTEX_BIT, vm, "main", NULL },
            { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fm, "main", NULL } };
        VkPipelineVertexInputStateCreateInfo vi = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
        VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, NULL, 0,
                                                      VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_FALSE };
        VkViewport vp = { 0, 0, W, H, 0, 1 }; VkRect2D sc = { { 0, 0 }, { W, H } };
        VkPipelineViewportStateCreateInfo vs = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, NULL, 0, 1, &vp, 1, &sc };
        VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
        rs.polygonMode = VK_POLYGON_MODE_FILL; rs.cullMode = VK_CULL_MODE_NONE; rs.lineWidth = 1;
        VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineColorBlendStateCreateInfo cb = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
        VkGraphicsPipelineCreateInfo gci = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, NULL, 0, 2, st, &vi, &ia, NULL, &vs, &rs,
                                             &ms, NULL, &cb, NULL, pl, rp, 0, VK_NULL_HANDLE, -1 };
        VkPipeline pipe; if ((r = CreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gci, NULL, &pipe))) FAIL("%s pipeline %d", cs[k].name, r);
        for (uint32_t rd = 0; rd < rounds; rd++) {
            memset(ptr[0], 0x5a, W * H * 4); memset(ptr[1], 0x5a, W * H * 4);
            ResetCommandBuffer(cmd, 0);
            VkCommandBufferBeginInfo cbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, NULL };
            BeginCommandBuffer(cmd, &cbi);
            VkImageMemoryBarrier ib = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, img,
                { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
            CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &ib);
            VkClearColorValue zero = { .uint32 = { 0, 0, 0, 0 } };
            VkImageSubresourceRange rr = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
            CmdClearColorImage(cmd, img, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &rr);
            CmdFillBuffer(cmd, bufs[1], 0, W * H * 4, 0);
            VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT,
                                   VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT };
            CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
            VkRenderPassBeginInfo rbi = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, NULL, rp, fb, { { 0, 0 }, { W, H } }, 0, NULL };
            CmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
            CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
            CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pl, 0, 1, &ds, 0, NULL);
            CmdPushConstants(cmd, pl, VK_SHADER_STAGE_FRAGMENT_BIT, 0, 8, &sb_addr);
            CmdDraw(cmd, 3, inst_n, 0, 0);
            CmdEndRenderPass(cmd);
            VkMemoryBarrier mb2 = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_SHADER_WRITE_BIT,
                                    VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_HOST_READ_BIT };
            CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_HOST_BIT, 0,
                               1, &mb2, 0, NULL, 0, NULL);
            VkBufferImageCopy cp = { 0, 0, 0, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, { 0, 0, 0 }, { W, H, 1 } };
            CmdCopyImageToBuffer(cmd, img, VK_IMAGE_LAYOUT_GENERAL, bufs[0], 1, &cp);
            VkMemoryBarrier hb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT };
            CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &hb, 0, NULL, 0, NULL);
            EndCommandBuffer(cmd);
            VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, 0, NULL, NULL, 1, &cmd, 0, NULL };
            ResetFences(dev, 1, &fence);
            if ((r = QueueSubmit(q, 1, &si, fence))) { printf("FSI UNCERTAIN submit %d\n", r); _exit(3); }
            if ((r = WaitForFences(dev, 1, &fence, VK_TRUE, 5000000000ull))) { printf("FSI UNCERTAIN fence %d\n", r); _exit(3); }
            const uint32_t *res = ptr[cs[k].img ? 0 : 1];
            uint32_t bad = 0, lo = UINT32_MAX, hi = 0;
            for (uint32_t i = 0; i < W * H; i++) { bad += res[i] != inst_n; if (res[i] < lo) lo = res[i]; if (res[i] > hi) hi = res[i]; }
            printf("FSI %s round %u: %u of %u pixels not %u (first %u, min %u, max %u)\n", cs[k].name, rd, bad, W * H, inst_n, res[0], lo, hi);
            if (cs[k].fsi == 1 && bad) bad_fsi |= 1;
            if (cs[k].fsi == 2 && bad) bad_fsi |= 2;
        }
    }
    DeviceWaitIdle(dev);
    /* 1: only the non-coherent cases lose increments (shader bug, not the interlock); 2 or 3: the interlock itself */
    printf(bad_fsi & 2 ? "FSI FAIL coherent interlocked cases lost increments\n"
           : bad_fsi ? "FSI PASS coherent (only non-coherent cases lost increments: needs coherent)\n" : "FSI PASS\n");
    return bad_fsi & 2 ? 1 : 0;
}
