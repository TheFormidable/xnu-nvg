/* task_pair (M11, ronda 47): with NVGMetal's object layout the task stage reads the mesh stage's table (set 0) instead of its
 * own (set 3), even compiled by the driver (object_core, rondas 45-46). Plain Vulkan: the mesh reads { 2, 9, out } from its uniform
 * buffer (set 0 binding 0), the task { 2, 5 } from its own; the mesh stores 0xC0DE0000 + the task's code at out[group].
 * Code 5: the task saw its buffer; 9: the mesh's. usage: task_pair <ICD dylib> <variant>
 * variant = <mesh d|p><task d|p>-<s1|s0b1|s3|push>[-one]: d dynamic / p plain uniform buffer; the task's buffer in set 1,
 * set 0 binding 1, set 3 (sets 1-2 empty) or push constants; -one binds every set in one call (else one call per set).
 * After -s3, flags (ronda 49, NVGMetal's object layout piece by piece): B both buffers at binding 640; F set 1 has a dynamic
 * uniform buffer for FRAGMENT (bound); H set 2 is an update-after-bind heap of 4096 sampled images (not bound); X set 3 has 32
 * sampled images and 8 samplers for TASK besides the buffer; V set 0's buffer for VERTEX|MESH|TESS; P a 48-byte push range for
 * VERTEX|FRAGMENT|MESH|TASK|TESS (nothing pushed), as NVGMetal's object layout has.
 * Prints PAIR PASS|FAIL <variant> code <c>; a fence not signalled in 10 s: PAIR FAIL <variant> hang, exit 3.
 * NVG_PB_ANY_DEVICE=1: any device (cloud self-test on lavapipe). */
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "tp_spv.h"

#define FAIL(...) do { printf("PAIR FAIL %s ", var); printf(__VA_ARGS__); printf("\n"); return 2; } while (0)
typedef PFN_vkVoidFunction (*PFN_icd_gipa)(VkInstance, const char *);
static PFN_vkGetDeviceProcAddr gdpa;
static VkDevice dev;
#define D(n) PFN_vk##n n = (PFN_vk##n)gdpa(dev, "vk" #n); if (!n) FAIL("missing vk" #n);

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    const char *lib = argc > 1 ? argv[1] : "build/libnvg_vulkan.dylib", *var = argc > 2 ? argv[2] : "dd-s1";
    if (strlen(var) < 5 || (var[0] != 'd' && var[0] != 'p') || (var[1] != 'd' && var[1] != 'p') || var[2] != '-') FAIL("variant");
    const int mdyn = var[0] == 'd', tdyn = var[1] == 'd', one = strstr(var, "-one") != NULL;
    const char *pl_ = var + 3;
    const int s1 = !strncmp(pl_, "s1", 2), s0b1 = !strncmp(pl_, "s0b1", 4), s3 = !strncmp(pl_, "s3", 2), push = !strncmp(pl_, "push", 4);
    if (!s1 && !s0b1 && !s3 && !push) FAIL("placement");
    const char *fl_ = s3 ? strchr(pl_, '-') : NULL;
    if (fl_ && !strcmp(fl_, "-one")) fl_ = NULL;
    const int fB = fl_ && strchr(fl_, 'B'), fF = fl_ && strchr(fl_, 'F'), fH = fl_ && strchr(fl_, 'H'), fX = fl_ && strchr(fl_, 'X'), fV = fl_ && strchr(fl_, 'V'), fP = fl_ && strchr(fl_, 'P');
    const uint32_t BIND = fB ? 640 : 0;
    int any = getenv("NVG_PB_ANY_DEVICE") && atoi(getenv("NVG_PB_ANY_DEVICE"));
    void *h = dlopen(lib, RTLD_NOW | RTLD_LOCAL);
    if (!h) FAIL("dlopen %s", dlerror());
    VkResult (*neg)(uint32_t *) = (VkResult (*)(uint32_t *))dlsym(h, "vk_icdNegotiateLoaderICDInterfaceVersion");
    PFN_icd_gipa gipa = (PFN_icd_gipa)dlsym(h, "vk_icdGetInstanceProcAddr");
    if (!neg || !gipa) FAIL("exports");
    uint32_t v = 5; VkResult r;
    if ((r = neg(&v))) FAIL("negotiate %d", r);
    PFN_vkCreateInstance CreateInstance = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
    VkApplicationInfo ai = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, "xnu-nvg-task-pair", 1, "xnu-nvg", 1, VK_API_VERSION_1_3 };
    VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &ai, 0, NULL, 0, NULL };
    VkInstance inst;
    if (!CreateInstance || (r = CreateInstance(&ici, NULL, &inst))) FAIL("vkCreateInstance %d", r);
#define I(n) PFN_vk##n n = (PFN_vk##n)gipa(inst, "vk" #n); if (!n) FAIL("missing vk" #n);
    I(EnumeratePhysicalDevices) I(GetPhysicalDeviceProperties2) I(GetPhysicalDeviceQueueFamilyProperties)
    I(GetPhysicalDeviceMemoryProperties) I(CreateDevice) I(GetDeviceProcAddr)
    gdpa = GetDeviceProcAddr;
    uint32_t n = 1; VkPhysicalDevice pd;
    if ((r = EnumeratePhysicalDevices(inst, &n, &pd)) < 0 || !n) FAIL("no physical device");
    VkPhysicalDeviceDriverProperties drv = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES };
    VkPhysicalDeviceProperties2 p2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &drv };
    GetPhysicalDeviceProperties2(pd, &p2);
    if (drv.driverID != VK_DRIVER_ID_NVIDIA_PROPRIETARY && !any) FAIL("not the proprietary NVIDIA driver");
    VkPhysicalDeviceMeshShaderFeaturesEXT mf = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT };
    mf.meshShader = mf.taskShader = VK_TRUE;
    VkPhysicalDeviceVulkan12Features f12 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &mf };
    f12.bufferDeviceAddress = VK_TRUE;
    if (fH) { f12.descriptorBindingSampledImageUpdateAfterBind = VK_TRUE; f12.descriptorBindingPartiallyBound = VK_TRUE; f12.descriptorIndexing = VK_TRUE; }
    VkPhysicalDeviceFeatures2 f2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &f12 };
    uint32_t qn = 8; VkQueueFamilyProperties qf[8]; GetPhysicalDeviceQueueFamilyProperties(pd, &qn, qf);
    uint32_t fam = UINT32_MAX; for (uint32_t i = 0; i < qn; i++) if (qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) { fam = i; break; }
    if (fam == UINT32_MAX) FAIL("no graphics family");
    float prio = 1; VkDeviceQueueCreateInfo qci = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, fam, 1, &prio };
    const char *ext[] = { "VK_EXT_mesh_shader" };
    VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &f2, 0, 1, &qci, 0, NULL, 1, ext, NULL };
    if ((r = CreateDevice(pd, &dci, NULL, &dev))) FAIL("vkCreateDevice %d", r);
    D(GetDeviceQueue) D(CreateBuffer) D(GetBufferMemoryRequirements) D(AllocateMemory) D(BindBufferMemory) D(MapMemory)
    D(CreateRenderPass) D(CreateFramebuffer) D(CreateDescriptorSetLayout) D(CreateDescriptorPool) D(AllocateDescriptorSets)
    D(UpdateDescriptorSets) D(CreatePipelineLayout) D(CreateShaderModule) D(CreateGraphicsPipelines) D(CreateCommandPool)
    D(AllocateCommandBuffers) D(BeginCommandBuffer) D(EndCommandBuffer) D(CmdPipelineBarrier) D(CmdBeginRenderPass)
    D(CmdEndRenderPass) D(CmdBindPipeline) D(CmdBindDescriptorSets) D(CmdPushConstants) D(CreateFence) D(WaitForFences)
    D(QueueSubmit) D(GetBufferDeviceAddress) D(DeviceWaitIdle)
    PFN_vkCmdDrawMeshTasksEXT CmdDrawMeshTasksEXT = (PFN_vkCmdDrawMeshTasksEXT)gdpa(dev, "vkCmdDrawMeshTasksEXT");
    if (!CmdDrawMeshTasksEXT) FAIL("missing vkCmdDrawMeshTasksEXT");
    VkQueue q; GetDeviceQueue(dev, fam, 0, &q);
    VkPhysicalDeviceMemoryProperties mp; GetPhysicalDeviceMemoryProperties(pd, &mp);

    /* one host-visible buffer: mesh data at 256, task data at 512, out at 1024 */
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, 4096,
        VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, 0, 0, NULL };
    VkBuffer buf; if (CreateBuffer(dev, &bi, NULL, &buf)) FAIL("buffer");
    VkMemoryRequirements req; GetBufferMemoryRequirements(dev, buf, &req);
    uint32_t mt = UINT32_MAX;
    for (uint32_t t = 0; t < mp.memoryTypeCount; t++)
        if ((req.memoryTypeBits & (1u << t)) && (mp.memoryTypes[t].propertyFlags & 6) == 6) { mt = t; break; }
    VkMemoryAllocateFlagsInfo fl = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, NULL, VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT, 0 };
    VkMemoryAllocateInfo mai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &fl, req.size, mt };
    VkDeviceMemory m; uint32_t *ptr;
    if (mt == UINT32_MAX || AllocateMemory(dev, &mai, NULL, &m) || BindBufferMemory(dev, buf, m, 0) ||
        MapMemory(dev, m, 0, 4096, 0, (void **)&ptr)) FAIL("buffer memory");
    memset(ptr, 0, 4096);
    VkBufferDeviceAddressInfo bda = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, buf };
    VkDeviceAddress addr = GetBufferDeviceAddress(dev, &bda), out = addr + 1024;
    ptr[64] = 2; ptr[65] = 9; ptr[66] = (uint32_t)out; ptr[67] = (uint32_t)(out >> 32);
    ptr[128] = 2; ptr[129] = 5;
    const uint32_t task_data[4] = { 2, 5, 0, 0 };

    VkSubpassDescription sd = { 0, VK_PIPELINE_BIND_POINT_GRAPHICS, 0, NULL, 0, NULL, NULL, NULL, 0, NULL };
    VkRenderPassCreateInfo rpci = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, NULL, 0, 0, NULL, 1, &sd, 0, NULL };
    VkRenderPass rp; if (CreateRenderPass(dev, &rpci, NULL, &rp)) FAIL("render pass");
    VkFramebufferCreateInfo fbci = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, NULL, 0, rp, 0, NULL, 16, 16, 1 };
    VkFramebuffer fb; if (CreateFramebuffer(dev, &fbci, NULL, &fb)) FAIL("framebuffer");
    const VkDescriptorType MT = mdyn ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    const VkDescriptorType TT = tdyn ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    const VkShaderStageFlags VT = VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT | VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT;
    VkDescriptorSetLayoutBinding b0[2] = { { BIND, MT, 1, VK_SHADER_STAGE_MESH_BIT_EXT | (fV ? VK_SHADER_STAGE_VERTEX_BIT | VT : 0), NULL }, { 1, TT, 1, VK_SHADER_STAGE_TASK_BIT_EXT, NULL } };
    VkDescriptorSetLayoutBinding bt[41]; uint32_t nbt = 0;
    bt[nbt++] = (VkDescriptorSetLayoutBinding){ BIND, TT, 1, VK_SHADER_STAGE_TASK_BIT_EXT, NULL };
    if (fX) {
        for (uint32_t i = 0; i < 32; i++) bt[nbt++] = (VkDescriptorSetLayoutBinding){ 32 + i, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_TASK_BIT_EXT, NULL };
        for (uint32_t i = 0; i < 8; i++) bt[nbt++] = (VkDescriptorSetLayoutBinding){ 160 + i, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_TASK_BIT_EXT, NULL };
    }
    VkDescriptorSetLayoutBinding bf = { BIND, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL };
    VkDescriptorSetLayoutBinding bh = { 0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 4096, VK_SHADER_STAGE_MESH_BIT_EXT | VK_SHADER_STAGE_FRAGMENT_BIT, NULL };
    VkDescriptorBindingFlags hfl = VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT | VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT;
    VkDescriptorSetLayoutBindingFlagsCreateInfo hfi = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO, NULL, 1, &hfl };
    VkDescriptorSetLayoutCreateInfo lf = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, 1, &bf };
    VkDescriptorSetLayoutCreateInfo lh = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, &hfi, VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT, 1, &bh };
    VkDescriptorSetLayoutCreateInfo l0 = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, s0b1 ? 2 : 1, b0 };
    VkDescriptorSetLayoutCreateInfo lt = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, nbt, bt };
    VkDescriptorSetLayoutCreateInfo le = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, 0, NULL };
    VkDescriptorSetLayout sl[4]; uint32_t nsets = 1, tset = 0;
    if (CreateDescriptorSetLayout(dev, &l0, NULL, &sl[0])) FAIL("set layout");
    if (s1) { if (CreateDescriptorSetLayout(dev, &lt, NULL, &sl[1])) FAIL("set layout"); nsets = 2; tset = 1; }
    if (s3) {
        if (CreateDescriptorSetLayout(dev, fF ? &lf : &le, NULL, &sl[1]) || CreateDescriptorSetLayout(dev, fH ? &lh : &le, NULL, &sl[2]) ||
            CreateDescriptorSetLayout(dev, &lt, NULL, &sl[3])) FAIL("set layout");
        nsets = 4; tset = 3;
    }
    VkDescriptorPoolSize ps[4] = { { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 4 }, { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 4 },
                                   { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 64 }, { VK_DESCRIPTOR_TYPE_SAMPLER, 16 } };
    VkDescriptorPoolCreateInfo dpci = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, NULL, 0, 4, 4, ps };
    VkDescriptorPool dp; if (CreateDescriptorPool(dev, &dpci, NULL, &dp)) FAIL("descriptor pool");
    /* the heap (H) is never bound: its set is not allocated (an update-after-bind pool would be needed) */
    VkDescriptorSet ds[4] = { 0 };
    for (uint32_t i = 0; i < nsets; i++) {
        if (fH && i == 2) continue;
        VkDescriptorSetAllocateInfo dsai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, NULL, dp, 1, &sl[i] };
        if (AllocateDescriptorSets(dev, &dsai, &ds[i])) FAIL("descriptor set %u", i);
    }
    VkDescriptorBufferInfo dm = { buf, mdyn ? 0 : 256, 256 }, dt = { buf, tdyn ? 0 : 512, 256 };
    VkWriteDescriptorSet w[2] = {
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, ds[0], BIND, 0, 1, MT, NULL, &dm, NULL },
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, s0b1 ? ds[0] : ds[tset], s0b1 ? 1 : BIND, 0, 1, TT, NULL, &dt, NULL } };
    UpdateDescriptorSets(dev, push ? 1 : 2, w, 0, NULL);
    VkDescriptorBufferInfo dfi = { buf, 0, 256 };
    VkWriteDescriptorSet wf = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, ds[1], BIND, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, NULL, &dfi, NULL };
    if (fF) UpdateDescriptorSets(dev, 1, &wf, 0, NULL);
    VkPushConstantRange pcr = { VK_SHADER_STAGE_TASK_BIT_EXT, 0, 16 };
    if (fP) pcr = (VkPushConstantRange){ VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_MESH_BIT_EXT |
                                         VK_SHADER_STAGE_TASK_BIT_EXT | VT, 0, 48 };
    VkPipelineLayoutCreateInfo plci = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, nsets, sl, push || fP ? 1 : 0, &pcr };
    VkPipelineLayout pl; if (CreatePipelineLayout(dev, &plci, NULL, &pl)) FAIL("pipeline layout");
    const uint32_t *tspv = s1 ? tp_task_s1_spv : s0b1 ? tp_task_s0b1_spv : s3 ? (fB ? tp_task_s3b640_spv : tp_task_s3_spv) : tp_task_push_spv;
    size_t tsz = s1 ? sizeof tp_task_s1_spv : s0b1 ? sizeof tp_task_s0b1_spv : s3 ? (fB ? sizeof tp_task_s3b640_spv : sizeof tp_task_s3_spv) : sizeof tp_task_push_spv;
    VkShaderModuleCreateInfo smt = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, tsz, tspv };
    VkShaderModuleCreateInfo smm = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, fB ? sizeof tp_mesh_b640_spv : sizeof tp_mesh_spv,
                                     fB ? tp_mesh_b640_spv : tp_mesh_spv };
    VkShaderModule tm, mm;
    if (CreateShaderModule(dev, &smt, NULL, &tm) || CreateShaderModule(dev, &smm, NULL, &mm)) FAIL("modules");
    VkPipelineShaderStageCreateInfo st[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_TASK_BIT_EXT, tm, "main", NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_MESH_BIT_EXT, mm, "main", NULL } };
    VkViewport vp = { 0, 0, 16, 16, 0, 1 }; VkRect2D sc = { { 0, 0 }, { 16, 16 } };
    VkPipelineViewportStateCreateInfo vs = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, NULL, 0, 1, &vp, 1, &sc };
    VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    rs.rasterizerDiscardEnable = VK_TRUE; rs.polygonMode = VK_POLYGON_MODE_FILL; rs.cullMode = VK_CULL_MODE_NONE; rs.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkGraphicsPipelineCreateInfo gci = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, NULL, 0, 2, st, NULL, NULL, NULL, &vs, &rs,
                                         &ms, NULL, NULL, NULL, pl, rp, 0, VK_NULL_HANDLE, -1 };
    VkPipeline pipe; if ((r = CreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gci, NULL, &pipe))) FAIL("pipeline %d", r);

    VkCommandPoolCreateInfo cpci = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, 0, fam };
    VkCommandPool pool; if (CreateCommandPool(dev, &cpci, NULL, &pool)) FAIL("command pool");
    VkCommandBufferAllocateInfo cai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, pool, 0, 1 };
    VkCommandBuffer cmd; if (AllocateCommandBuffers(dev, &cai, &cmd)) FAIL("command buffer");
    VkFenceCreateInfo fci = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VkFence fence; if (CreateFence(dev, &fci, NULL, &fence)) FAIL("fence");
    VkCommandBufferBeginInfo cbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, NULL };
    BeginCommandBuffer(cmd, &cbi);
    VkRenderPassBeginInfo rbi = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, NULL, rp, fb, { { 0, 0 }, { 16, 16 } }, 0, NULL };
    CmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
    CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
    /* dynamic offsets in set order: the mesh's (set 0 binding 0), then the task's */
    uint32_t dyn[2], nd = 0, d0 = 0;
    if (mdyn) dyn[nd++] = 256;
    if (s0b1 && tdyn) dyn[nd++] = 512;
    d0 = nd;
    if ((s1 || s3) && tdyn) dyn[nd++] = 512;
    if ((one || s0b1 || push) && (fF || fH)) FAIL("-one with F or H");
    if (one || s0b1 || push) CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pl, 0, nsets, ds, nd, dyn);
    else {
        CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pl, 0, 1, ds, d0, dyn);
        if (fF) { const uint32_t z = 0; CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pl, 1, 1, &ds[1], 1, &z); }
        CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pl, tset, 1, &ds[tset], nd - d0, dyn + d0);
    }
    if (push) CmdPushConstants(cmd, pl, VK_SHADER_STAGE_TASK_BIT_EXT, 0, 16, task_data);
    CmdDrawMeshTasksEXT(cmd, 1, 1, 1);
    CmdEndRenderPass(cmd);
    VkMemoryBarrier hb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT };
    CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &hb, 0, NULL, 0, NULL);
    EndCommandBuffer(cmd);
    VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, 0, NULL, NULL, 1, &cmd, 0, NULL };
    if ((r = QueueSubmit(q, 1, &si, fence))) { printf("PAIR FAIL %s submit %d\n", var, r); _exit(3); }
    if ((r = WaitForFences(dev, 1, &fence, VK_TRUE, 10000000000ull))) { printf("PAIR FAIL %s hang (fence %d)\n", var, r); _exit(3); }
    const uint32_t *o = ptr + 256;
    const int ok = o[0] == 0xC0DE0005u && o[1] == 0xC0DE0005u && o[2] == 0;
    printf("PAIR %s %s code %x out %08x %08x %08x\n", ok ? "PASS" : "FAIL", var, o[0] & 0xffff, o[0], o[1], o[2]);
    DeviceWaitIdle(dev);
    return ok ? 0 : 1;
}
