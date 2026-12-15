/* task_baseline (M11, 15-dic): NVGMetal's object functions hang the GPU (Xid 109) as soon as the task stage reads any
 * resource (K1 ronda 35: buffer, bytes, constant, private, fixed index, no mesh launch: all hang; none: draws).
 * This probe takes NVGMetal out: plain Vulkan from SPIR-V, the driver compiles task + mesh + fragment; the task stage
 * reads its two codes from one resource kind, the mesh covers the left (workgroup 0) or right half, the fragment stores
 * the code to an R32_UINT image. usage: task_baseline <ICD dylib> <const|ubo|ubodyn|ssbo|bda>
 * Prints TASK PASS|FAIL <variant>; a fence not signalled in 10 s: TASK FAIL <variant> hang, exit 3.
 * NVG_PB_ANY_DEVICE=1: any device (cloud self-test on lavapipe). */
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "tb_spv.h"

#define W 64u
#define H 64u
#define FAIL(...) do { printf("TASK FAIL %s ", var); printf(__VA_ARGS__); printf("\n"); return 2; } while (0)
typedef PFN_vkVoidFunction (*PFN_icd_gipa)(VkInstance, const char *);
static PFN_vkGetDeviceProcAddr gdpa;
static VkDevice dev;
#define D(n) PFN_vk##n n = (PFN_vk##n)gdpa(dev, "vk" #n); if (!n) FAIL("missing vk" #n);

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IONBF, 0);
    const char *lib = argc > 1 ? argv[1] : "build/libnvg_vulkan.dylib", *var = argc > 2 ? argv[2] : "const";
    const uint32_t *tspv; size_t tsize;
    if (!strcmp(var, "const")) { tspv = t_const_spv; tsize = sizeof t_const_spv; }
    else if (!strcmp(var, "ubo")) { tspv = t_ubo_spv; tsize = sizeof t_ubo_spv; }
    else if (!strcmp(var, "ubodyn")) { tspv = t_ubodyn_spv; tsize = sizeof t_ubodyn_spv; }
    else if (!strcmp(var, "ssbo")) { tspv = t_ssbo_spv; tsize = sizeof t_ssbo_spv; }
    else if (!strcmp(var, "bda")) { tspv = t_bda_spv; tsize = sizeof t_bda_spv; }
    /* inject (import only): the uniform buffers hold NVGMetal's address table, entry 0 = the buffer + 256, where the two
     * float4 an object function reads by threadgroup carry the payload this mesh reads (code bits, x0) */
    else if (!strcmp(var, "inject")) { tspv = t_ubodyn_spv; tsize = sizeof t_ubodyn_spv; }
    /* inject-b0 / inject-b3: the table only behind binding 0 / binding 3 (the other one zeros): which binding bank 2 is;
     * inject-dyn: the table behind binding 3 at dynamic offset 256 (NVGMetal binds its table at an upload offset) */
    /* swap-const / swap-ubodyn (mode swap FILE): the driver's pipeline of that task (reading nothing / binding 3), its task
     * binary replaced by FILE (NVGMetal's), recreated from binaries in-process; inject's table data */
    else if (!strcmp(var, "swap-const")) { tspv = t_const_spv; tsize = sizeof t_const_spv; }
    else if (!strcmp(var, "swap-ubodyn")) { tspv = t_ubodyn_spv; tsize = sizeof t_ubodyn_spv; }
    else if (!strcmp(var, "inject-b0") || !strcmp(var, "inject-b3") || !strcmp(var, "inject-dyn")) { tspv = t_ubodyn_spv; tsize = sizeof t_ubodyn_spv; }
    else FAIL("unknown variant");
    int any = getenv("NVG_PB_ANY_DEVICE") && atoi(getenv("NVG_PB_ANY_DEVICE"));
    void *h = dlopen(lib, RTLD_NOW | RTLD_LOCAL);
    if (!h) FAIL("dlopen %s", dlerror());
    VkResult (*neg)(uint32_t *) = (VkResult (*)(uint32_t *))dlsym(h, "vk_icdNegotiateLoaderICDInterfaceVersion");
    PFN_icd_gipa gipa = (PFN_icd_gipa)dlsym(h, "vk_icdGetInstanceProcAddr");
    if (!neg || !gipa) FAIL("exports");
    uint32_t v = 5; VkResult r;
    if ((r = neg(&v))) FAIL("negotiate %d", r);
    PFN_vkCreateInstance CreateInstance = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
    VkApplicationInfo ai = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, "xnu-nvg-task", 1, "xnu-nvg", 1, VK_API_VERSION_1_3 };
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
    printf("TASK device=%s driver=%s (%s)\n", p2.properties.deviceName, drv.driverName, drv.driverInfo);
    if (drv.driverID != VK_DRIVER_ID_NVIDIA_PROPRIETARY && !any) FAIL("not the proprietary NVIDIA driver");
    VkPhysicalDeviceMeshShaderFeaturesEXT mf = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT };
    VkPhysicalDeviceVulkan12Features f12 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &mf };
    VkPhysicalDeviceFeatures2 f2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &f12 };
    GetPhysicalDeviceFeatures2(pd, &f2);
    if (!mf.meshShader || !mf.taskShader || !f12.bufferDeviceAddress || !f2.features.fragmentStoresAndAtomics) FAIL("features");
    VkPhysicalDeviceMeshShaderFeaturesEXT mf_on = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT };
    mf_on.meshShader = mf_on.taskShader = VK_TRUE;
    VkPhysicalDeviceVulkan12Features f12_on = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &mf_on };
    f12_on.bufferDeviceAddress = VK_TRUE;
    VkPhysicalDeviceFeatures2 f2_on = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &f12_on };
    f2_on.features.fragmentStoresAndAtomics = VK_TRUE;
    uint32_t qn = 8; VkQueueFamilyProperties qf[8]; GetPhysicalDeviceQueueFamilyProperties(pd, &qn, qf);
    uint32_t fam = UINT32_MAX; for (uint32_t i = 0; i < qn; i++) if (qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) { fam = i; break; }
    if (fam == UINT32_MAX) FAIL("no graphics family");
    float prio = 1; VkDeviceQueueCreateInfo qci = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, fam, 1, &prio };
    VkPhysicalDevicePipelineBinaryFeaturesKHR pbf = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_BINARY_FEATURES_KHR, NULL, VK_TRUE };
    mf_on.pNext = &pbf;
    const char *ext[] = { "VK_EXT_mesh_shader", "VK_KHR_pipeline_binary", "VK_KHR_maintenance5" };
    const int next = argc > 4 ? 3 : 1;
    VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &f2_on, 0, 1, &qci, 0, NULL, (uint32_t)next, ext, NULL };
    if (next == 1) mf_on.pNext = NULL;
    if ((r = CreateDevice(pd, &dci, NULL, &dev))) FAIL("vkCreateDevice %d", r);
    D(GetDeviceQueue) D(CreateBuffer) D(GetBufferMemoryRequirements) D(AllocateMemory) D(BindBufferMemory) D(MapMemory)
    D(CreateImage) D(GetImageMemoryRequirements) D(BindImageMemory) D(CreateImageView) D(CreateRenderPass) D(CreateFramebuffer)
    D(CreateDescriptorSetLayout) D(CreateDescriptorPool) D(AllocateDescriptorSets) D(UpdateDescriptorSets) D(CreatePipelineLayout)
    D(CreateShaderModule) D(CreateGraphicsPipelines) D(CreateCommandPool) D(AllocateCommandBuffers) D(BeginCommandBuffer)
    D(EndCommandBuffer) D(CmdPipelineBarrier) D(CmdClearColorImage) D(CmdBeginRenderPass) D(CmdEndRenderPass)
    D(CmdBindPipeline) D(CmdBindDescriptorSets) D(CmdPushConstants) D(CmdCopyImageToBuffer) D(CreateFence)
    D(WaitForFences) D(QueueSubmit) D(GetBufferDeviceAddress) D(DeviceWaitIdle)
    PFN_vkCreatePipelineBinariesKHR CreatePipelineBinariesKHR = (PFN_vkCreatePipelineBinariesKHR)gdpa(dev, "vkCreatePipelineBinariesKHR");
    PFN_vkGetPipelineBinaryDataKHR GetPipelineBinaryDataKHR = (PFN_vkGetPipelineBinaryDataKHR)gdpa(dev, "vkGetPipelineBinaryDataKHR");
    PFN_vkReleaseCapturedPipelineDataKHR ReleaseCapturedPipelineDataKHR =
        (PFN_vkReleaseCapturedPipelineDataKHR)gdpa(dev, "vkReleaseCapturedPipelineDataKHR");
    const char *mode = argc > 4 ? argv[3] : "", *dir = argc > 4 ? argv[4] : "";
    const int swp = !strcmp(mode, "swap"), exp = !strcmp(mode, "export") || swp, imp = !strcmp(mode, "import");
    if ((exp || imp) && (!CreatePipelineBinariesKHR || !GetPipelineBinaryDataKHR || !ReleaseCapturedPipelineDataKHR)) FAIL("no VK_KHR_pipeline_binary");
    PFN_vkCmdDrawMeshTasksEXT CmdDrawMeshTasksEXT = (PFN_vkCmdDrawMeshTasksEXT)gdpa(dev, "vkCmdDrawMeshTasksEXT");
    if (!CmdDrawMeshTasksEXT) FAIL("missing vkCmdDrawMeshTasksEXT");
    VkQueue q; GetDeviceQueue(dev, fam, 0, &q);
    VkPhysicalDeviceMemoryProperties mp; GetPhysicalDeviceMemoryProperties(pd, &mp);

    /* host-visible buffers: 0 readback, 1 the codes (uniform, storage and device address); codes 11 and 22 at .x of v[0], v[1] */
    VkBuffer bufs[2]; uint32_t *ptr[2];
    for (int i = 0; i < 2; i++) {
        VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, W * H * 4,
            i ? VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT
              : VK_BUFFER_USAGE_TRANSFER_DST_BIT, 0, 0, NULL };
        if (CreateBuffer(dev, &bi, NULL, &bufs[i])) FAIL("buffer");
        VkMemoryRequirements req; GetBufferMemoryRequirements(dev, bufs[i], &req);
        uint32_t mt = UINT32_MAX;
        for (uint32_t t = 0; t < mp.memoryTypeCount; t++)
            if ((req.memoryTypeBits & (1u << t)) && (mp.memoryTypes[t].propertyFlags & 6) == 6) { mt = t; break; }
        VkMemoryAllocateFlagsInfo fl = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, NULL, VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT, 0 };
        VkMemoryAllocateInfo mai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, i ? &fl : NULL, req.size, mt };
        VkDeviceMemory m;
        if (mt == UINT32_MAX || AllocateMemory(dev, &mai, NULL, &m) || BindBufferMemory(dev, bufs[i], m, 0) ||
            MapMemory(dev, m, 0, W * H * 4, 0, (void **)&ptr[i])) FAIL("buffer memory");
    }
    memset(ptr[0], 0x5a, W * H * 4); memset(ptr[1], 0, W * H * 4);
    ptr[1][0] = 11; ptr[1][4] = 22;
    VkBufferDeviceAddressInfo bda = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, bufs[1] };
    VkDeviceAddress addr = GetBufferDeviceAddress(dev, &bda);
    const int inj = !strncmp(var, "inject", 6) || !strncmp(var, "swap-", 5);
    uint32_t off0 = 0, off3 = 0, dyn = 0;   /* binding 0's and 3's descriptor offsets, binding 3's dynamic offset */
    if (inj) {
        memset(ptr[1], 0, W * H * 4);
        uint64_t colors = addr + 4096; uint32_t tab = 0;
        if (!strcmp(var, "inject-b0")) off3 = 8192;               /* 8192: zeros */
        if (!strcmp(var, "inject-b3")) off0 = 8192;
        if (!strcmp(var, "inject-dyn")) { off0 = 8192; dyn = 256; tab = 256; }
        memcpy((uint8_t *)ptr[1] + tab, &colors, 8);
        const float m1 = -1.0f, z = 0.0f;
        ptr[1][1024] = 11; memcpy(&ptr[1][1025], &m1, 4); ptr[1][1028] = 22; memcpy(&ptr[1][1029], &z, 4);
    }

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

    VkSubpassDescription sd = { 0, VK_PIPELINE_BIND_POINT_GRAPHICS, 0, NULL, 0, NULL, NULL, NULL, 0, NULL };
    VkRenderPassCreateInfo rpci = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, NULL, 0, 0, NULL, 1, &sd, 0, NULL };
    VkRenderPass rp; if (CreateRenderPass(dev, &rpci, NULL, &rp)) FAIL("render pass");
    VkFramebufferCreateInfo fbci = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, NULL, 0, rp, 0, NULL, W, H, 1 };
    VkFramebuffer fb; if (CreateFramebuffer(dev, &fbci, NULL, &fb)) FAIL("framebuffer");
    VkDescriptorSetLayoutBinding lb[4] = {
        { 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_TASK_BIT_EXT, NULL },
        { 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_TASK_BIT_EXT, NULL },
        { 2, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL },
        { 3, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_TASK_BIT_EXT, NULL } };
    VkDescriptorSetLayoutCreateInfo slci = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, 4, lb };
    VkDescriptorSetLayout sl; if (CreateDescriptorSetLayout(dev, &slci, NULL, &sl)) FAIL("set layout");
    VkDescriptorPoolSize ps[4] = { { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1 }, { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1 },
                                   { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1 }, { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1 } };
    VkDescriptorPoolCreateInfo dpci = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, NULL, 0, 1, 4, ps };
    VkDescriptorPool dp; if (CreateDescriptorPool(dev, &dpci, NULL, &dp)) FAIL("descriptor pool");
    VkDescriptorSetAllocateInfo dsai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, NULL, dp, 1, &sl };
    VkDescriptorSet ds; if (AllocateDescriptorSets(dev, &dsai, &ds)) FAIL("descriptor set");
    VkDescriptorBufferInfo dbi = { bufs[1], off0, 256 }, dbi3 = { bufs[1], off3, 256 };
    VkDescriptorImageInfo dii = { VK_NULL_HANDLE, iv, VK_IMAGE_LAYOUT_GENERAL };
    VkWriteDescriptorSet wds[4] = {
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, ds, 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, NULL, &dbi, NULL },
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, ds, 1, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, NULL, &dbi, NULL },
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, ds, 2, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &dii, NULL, NULL },
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, ds, 3, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, NULL, &dbi3, NULL } };
    UpdateDescriptorSets(dev, 4, wds, 0, NULL);
    VkPushConstantRange pcr = { VK_SHADER_STAGE_TASK_BIT_EXT, 0, 8 };
    VkPipelineLayoutCreateInfo plci = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, 1, &sl, 1, &pcr };
    VkPipelineLayout pl; if (CreatePipelineLayout(dev, &plci, NULL, &pl)) FAIL("pipeline layout");

    VkShaderModuleCreateInfo smt = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, tsize, tspv };
    VkShaderModuleCreateInfo smm = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof tb_mesh_spv, tb_mesh_spv };
    VkShaderModuleCreateInfo smf = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof tb_frag_spv, tb_frag_spv };
    VkShaderModule tm, mm, fm;
    if (CreateShaderModule(dev, &smt, NULL, &tm) || CreateShaderModule(dev, &smm, NULL, &mm) || CreateShaderModule(dev, &smf, NULL, &fm)) FAIL("modules");
    VkPipelineShaderStageCreateInfo st[3] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_TASK_BIT_EXT, tm, "main", NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_MESH_BIT_EXT, mm, "main", NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fm, "main", NULL } };
    VkViewport vp = { 0, 0, W, H, 0, 1 }; VkRect2D sc = { { 0, 0 }, { W, H } };
    VkPipelineViewportStateCreateInfo vs = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, NULL, 0, 1, &vp, 1, &sc };
    VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    rs.polygonMode = VK_POLYGON_MODE_FILL; rs.cullMode = VK_CULL_MODE_NONE; rs.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendStateCreateInfo cb = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    VkGraphicsPipelineCreateInfo gci = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, NULL, 0, 3, st, NULL, NULL, NULL, &vs, &rs,
                                         &ms, NULL, &cb, NULL, pl, rp, 0, VK_NULL_HANDLE, -1 };
    VkPipeline pipe;
    VkPipelineCreateFlags2CreateInfoKHR cfl = { VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO_KHR, NULL, VK_PIPELINE_CREATE_2_CAPTURE_DATA_BIT_KHR };
    if (exp) gci.pNext = &cfl;
    if (imp) {
        VkPipelineBinaryKeyKHR k[3]; VkPipelineBinaryDataKHR dd[3]; VkPipelineBinaryKHR b[3];
        for (int i = 0; i < 3; i++) {
            char path[1024]; FILE *f;
            snprintf(path, sizeof path, "%s/%d.key", dir, i);
            k[i] = (VkPipelineBinaryKeyKHR){ VK_STRUCTURE_TYPE_PIPELINE_BINARY_KEY_KHR };
            if (!(f = fopen(path, "rb")) || fread(&k[i].keySize, 4, 1, f) != 1 || k[i].keySize > sizeof k[i].key ||
                fread(k[i].key, 1, k[i].keySize, f) != k[i].keySize) FAIL("read %s", path);
            fclose(f);
            snprintf(path, sizeof path, "%s/%d.bin", dir, i);
            if (!(f = fopen(path, "rb"))) FAIL("read %s", path);
            static uint8_t store[3][1 << 20];
            dd[i].dataSize = fread(store[i], 1, sizeof store[i], f); dd[i].pData = store[i];
            fclose(f);
            printf("TASK import %d: key %u B, data %zu B\n", i, k[i].keySize, dd[i].dataSize);
        }
        VkPipelineBinaryKeysAndDataKHR kd = { 3, k, dd };
        VkPipelineBinaryHandlesInfoKHR hh = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_HANDLES_INFO_KHR, NULL, 3, b };
        VkPipelineBinaryCreateInfoKHR bc = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_CREATE_INFO_KHR, NULL, &kd, VK_NULL_HANDLE, NULL };
        if ((r = CreatePipelineBinariesKHR(dev, &bc, NULL, &hh))) FAIL("create binaries %d", r);
        VkPipelineBinaryInfoKHR pbi = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_INFO_KHR, NULL, 3, b };
        for (int i = 0; i < 3; i++) st[i].module = VK_NULL_HANDLE;
        gci.pNext = &pbi;
        if ((r = CreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gci, NULL, &pipe))) FAIL("pipeline from binaries %d", r);
        printf("TASK import: pipeline from binaries ok\n");
    } else if ((r = CreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gci, NULL, &pipe))) FAIL("pipeline %d", r);
    if (exp) {
        VkPipelineBinaryKHR b[4];
        VkPipelineBinaryHandlesInfoKHR hh = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_HANDLES_INFO_KHR };
        VkPipelineBinaryCreateInfoKHR bc = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_CREATE_INFO_KHR, NULL, NULL, pipe, NULL };
        if ((r = CreatePipelineBinariesKHR(dev, &bc, NULL, &hh)) || hh.pipelineBinaryCount > 4) FAIL("binaries count %d", r);
        hh.pPipelineBinaries = b;
        if ((r = CreatePipelineBinariesKHR(dev, &bc, NULL, &hh))) FAIL("binaries %d", r);
        static VkPipelineBinaryKeyKHR keys[4]; static VkPipelineBinaryDataKHR dat[4]; static uint8_t store[4][1 << 20];
        for (uint32_t i = 0; i < hh.pipelineBinaryCount; i++) {
            VkPipelineBinaryDataInfoKHR di = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_DATA_INFO_KHR, NULL, b[i] };
            VkPipelineBinaryKeyKHR key = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_KEY_KHR };
            size_t sz = 0; uint8_t *data = store[i];
            if ((r = GetPipelineBinaryDataKHR(dev, &di, &key, &sz, NULL)) || sz > sizeof store[i]) FAIL("binary size %d", r);
            if ((r = GetPipelineBinaryDataKHR(dev, &di, &key, &sz, data))) FAIL("binary data %d", r);
            keys[i] = key; dat[i] = (VkPipelineBinaryDataKHR){ sz, data };
            if (swp) {
                if ((key.key[16] | key.key[17] << 8) == 6) {   /* the task slot: NVGMetal's binary in its place */
                    FILE *f = fopen(dir, "rb"); if (!f) FAIL("read %s", dir);
                    dat[i].dataSize = fread(data, 1, sizeof store[i], f); fclose(f);
                    printf("TASK swap: task binary %zu B -> %s (%zu B)\n", sz, dir, dat[i].dataSize);
                }
                continue;
            }
            char path[1024]; FILE *f;
            snprintf(path, sizeof path, "%s/%u.key", dir, i);
            if (!(f = fopen(path, "wb"))) FAIL("write %s", path);
            fwrite(&key.keySize, 4, 1, f); fwrite(key.key, 1, key.keySize, f); fclose(f);
            snprintf(path, sizeof path, "%s/%u.bin", dir, i);
            if (!(f = fopen(path, "wb"))) FAIL("write %s", path);
            fwrite(data, 1, sz, f); fclose(f);
            printf("TASK export %u: key %u B (slot %u), data %zu B\n", i, key.keySize, key.key[16] | key.key[17] << 8, sz);
        }
        VkReleaseCapturedPipelineDataInfoKHR rel = { VK_STRUCTURE_TYPE_RELEASE_CAPTURED_PIPELINE_DATA_INFO_KHR, NULL, pipe };
        ReleaseCapturedPipelineDataKHR(dev, &rel, NULL);
        if (swp) {
            uint32_t nb = hh.pipelineBinaryCount; VkPipelineBinaryKHR nbin[4];
            VkPipelineBinaryKeysAndDataKHR kd = { nb, keys, dat };
            VkPipelineBinaryHandlesInfoKHR h2 = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_HANDLES_INFO_KHR, NULL, nb, nbin };
            VkPipelineBinaryCreateInfoKHR bc2 = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_CREATE_INFO_KHR, NULL, &kd, VK_NULL_HANDLE, NULL };
            if ((r = CreatePipelineBinariesKHR(dev, &bc2, NULL, &h2))) FAIL("swap binaries %d", r);
            VkPipelineBinaryInfoKHR pbi = { VK_STRUCTURE_TYPE_PIPELINE_BINARY_INFO_KHR, NULL, nb, nbin };
            for (int i = 0; i < 3; i++) st[i].module = VK_NULL_HANDLE;
            gci.pNext = &pbi;
            VkPipeline p2;
            if ((r = CreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gci, NULL, &p2))) FAIL("swap pipeline from binaries %d", r);
            pipe = p2;   /* the driver's own stays alive (its keys) */
            printf("TASK swap: pipeline from binaries ok\n");
        }
    }

    VkCommandPoolCreateInfo cpci = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, 0, fam };
    VkCommandPool pool; if (CreateCommandPool(dev, &cpci, NULL, &pool)) FAIL("command pool");
    VkCommandBufferAllocateInfo cai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, pool, 0, 1 };
    VkCommandBuffer cmd; if (AllocateCommandBuffers(dev, &cai, &cmd)) FAIL("command buffer");
    VkFenceCreateInfo fci = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VkFence fence; if (CreateFence(dev, &fci, NULL, &fence)) FAIL("fence");
    VkCommandBufferBeginInfo cbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, NULL };
    BeginCommandBuffer(cmd, &cbi);
    VkImageMemoryBarrier ib = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
        VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, img,
        { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
    CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &ib);
    VkClearColorValue zero = { .uint32 = { 0, 0, 0, 0 } };
    VkImageSubresourceRange rr = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    CmdClearColorImage(cmd, img, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &rr);
    VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_WRITE_BIT };
    CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
    VkRenderPassBeginInfo rbi = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, NULL, rp, fb, { { 0, 0 }, { W, H } }, 0, NULL };
    CmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
    CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
    CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pl, 0, 1, &ds, 1, &dyn);
    CmdPushConstants(cmd, pl, VK_SHADER_STAGE_TASK_BIT_EXT, 0, 8, &addr);
    CmdDrawMeshTasksEXT(cmd, 2, 1, 1);
    CmdEndRenderPass(cmd);
    VkMemoryBarrier mb2 = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT };
    CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &mb2, 0, NULL, 0, NULL);
    VkBufferImageCopy cp = { 0, 0, 0, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, { 0, 0, 0 }, { W, H, 1 } };
    CmdCopyImageToBuffer(cmd, img, VK_IMAGE_LAYOUT_GENERAL, bufs[0], 1, &cp);
    VkMemoryBarrier hb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT };
    CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &hb, 0, NULL, 0, NULL);
    EndCommandBuffer(cmd);
    VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, 0, NULL, NULL, 1, &cmd, 0, NULL };
    if ((r = QueueSubmit(q, 1, &si, fence))) { printf("TASK FAIL %s submit %d\n", var, r); _exit(3); }
    if ((r = WaitForFences(dev, 1, &fence, VK_TRUE, 10000000000ull))) { printf("TASK FAIL %s hang (fence %d)\n", var, r); _exit(3); }
    const uint32_t *res = ptr[0];
    uint32_t bad = 0;
    for (uint32_t y = 0; y < H; y++) for (uint32_t x = 0; x < W; x++) bad += res[y * W + x] != (x < W / 2 ? 11u : 22u);
    printf("TASK %s: left %u right %u (want 11 22); %u of %u wrong\n", var, res[32 * W + 8], res[32 * W + 56], bad, W * H);
    DeviceWaitIdle(dev);
    printf("TASK %s %s\n", bad ? "FAIL" : "PASS", var);
    return bad ? 1 : 0;
}
