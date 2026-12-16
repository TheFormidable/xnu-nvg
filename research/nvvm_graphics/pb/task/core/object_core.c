/* object_core (M11, 15-dic): NVGMetal's object draws hang the GPU (Xid 109) once the task reads its table, while the driver's own
 * task + mesh with resources draws (task_baseline, ronda 36) and our task NVuc inside the driver's pipeline draws (ronda 40).
 * This probe keeps NVGMetal's device, object layout and render encoder (metal/core: nvg_device, nvg_render) and takes our
 * compiler out: the driver compiles the task (GLSL reading set 3's table, oc_table.task, or nothing, oc_const.task) and the mesh
 * (stores 0xC0DE0000 + payload at [[buffer(1)]][group] of set 0's table, no primitives, rasterization off).
 * The vertex/mesh [[buffer(0)]] holds { 2, 9 } and the fragment's { 2, 11 }: the code tells which table the task saw
 * (5 its own, set 3; 9 set 0's; 11 set 1's; 0 none).
 * usage: NVG_MESH=1 object_core <ICD library> <table|const|table0|raw|rawdyn>   (table0: the task's buffer says 0 groups;
 * raw: NVGMetal's object layout and set layouts, but sets, pipeline and commands made here without the encoder: set 0's
 * table dynamic, set 3's as the layout says; rawdyn: the same pipeline with a dynamic offset count of 1 for set 3 too if the
 * layout's set 3 table is dynamic)
 * Prints OBJCORE PASS|FAIL <variant>; not completed in 20 s: OBJCORE FAIL <variant> hang, exit 3.
 * OBJCORE_ANY_DEVICE=1: any device (cloud self-test on lavapipe). */
#include "nvg_render.h"
#include "nvg_device_internal.h"
#include "nvg_queue.h"
#include "nvg_texture.h"
#include <dlfcn.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <vulkan/vulkan.h>
#include "oc_spv.h"

typedef PFN_vkVoidFunction (*PFN_icd_gipa)(VkInstance, const char *);
static struct nvg_device *D;
static const char *var = "table";
#define FAIL(...) do { printf("OBJCORE FAIL %s ", var); printf(__VA_ARGS__); printf("\n"); return 2; } while (0)
static void on_alarm(int s) { (void)s; static const char m[] = "OBJCORE FAIL hang: not completed after 20 s\n"; if (write(1, m, sizeof m - 1) < 0) _exit(4); _exit(3); }

/* the textures package is not linked: a pass without attachments never asks for these */
VkImageView nvg_texture_attachment_view(struct nvg_device *d, struct nvg_texture *t, uint32_t mip, uint32_t base, uint32_t layers)
{ (void)d; (void)t; (void)mip; (void)base; (void)layers; return VK_NULL_HANDLE; }
struct nvg_hz_use nvg_texture_use(const struct nvg_texture *t, uint32_t base_mip, uint32_t mips, uint32_t base_layer,
                                  uint32_t layers, uint64_t stages, uint64_t access, uint32_t layout)
{ (void)t; (void)base_mip; (void)mips; (void)base_layer; (void)layers; (void)stages; (void)access; (void)layout;
  struct nvg_hz_use u; memset(&u, 0, sizeof u); return u; }

struct obj_ctx { VkShaderModule task, mesh; unsigned builds; };
static VkResult build_obj(void *ctx, const VkGraphicsPipelineCreateInfo *ci, const struct nvg_render_state *rs,
                          const uint32_t local[NVG_MESH_KEY_WORDS], VkPipeline *out, char *why, size_t why_len)
{
    (void)rs; (void)local;
    struct obj_ctx *m = ctx;
    VkPipelineShaderStageCreateInfo st[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_TASK_BIT_EXT, m->task, "main", NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_MESH_BIT_EXT, m->mesh, "main", NULL } };
    VkGraphicsPipelineCreateInfo c = *ci;
    c.stageCount = 2; c.pStages = st;
    m->builds++;
    PFN_vkCreateGraphicsPipelines cgp = (PFN_vkCreateGraphicsPipelines)nvg_device_gdpa(D)(nvg_device_vk(D), "vkCreateGraphicsPipelines");
    VkResult r = cgp(nvg_device_vk(D), VK_NULL_HANDLE, 1, &c, NULL, out);
    if (r) snprintf(why, why_len, "vkCreateGraphicsPipelines %d", r);
    return r;
}

static VkDescriptorSetLayout raw_l3, raw_l0;
#define G(n) PFN_vk##n n = (PFN_vk##n)nvg_device_gdpa(D)(dev, "vk" #n); if (!n) FAIL("missing vk" #n);
/* raw: NVGMetal's layouts, everything else plain Vulkan */
static int raw_draw(struct obj_ctx *oc, const char *var)
{
    VkDevice dev = nvg_device_vk(D);
    G(CreateDescriptorPool) G(AllocateDescriptorSets) G(UpdateDescriptorSets) G(CreateCommandPool) G(AllocateCommandBuffers)
    G(BeginCommandBuffer) G(EndCommandBuffer) G(CmdBindPipeline) G(CmdBindDescriptorSets) G(CmdPipelineBarrier) G(CreateFence)
    G(WaitForFences) G(QueueSubmit) G(GetDeviceQueue) G(CmdBeginRendering) G(CmdEndRendering) G(CmdPushConstants)
    PFN_vkCmdDrawMeshTasksEXT CmdDrawMeshTasksEXT = (PFN_vkCmdDrawMeshTasksEXT)nvg_device_gdpa(D)(dev, "vkCmdDrawMeshTasksEXT");
    if (!CmdDrawMeshTasksEXT) FAIL("missing vkCmdDrawMeshTasksEXT");
    const VkDescriptorSetLayoutCreateInfo *os[4]; const VkPushConstantRange *op = NULL;
    VkPipelineLayout ol = nvg_device_object_layout(D, os, &op);
    if (!ol) FAIL("no object layout");
    /* raw3<parts>: set 3 rebuilt here from NVGMetal's bindings: m = only the table; t textures, s samplers, i storage images
     * (each with the table); p = all of them as plain types (no mutable lists); the rest of the layout is NVGMetal's, but
     * Z: set 0 = only its table (dynamic, VERTEX|MESH|tess as NVGMetal's), E: sets 1 and 2 empty layouts, Q: no push range */
    static VkDescriptorSetLayoutBinding nb[400]; static VkMutableDescriptorTypeListEXT nml[400];
    static VkMutableDescriptorTypeCreateInfoEXT nmi; static VkDescriptorSetLayoutCreateInfo n3;
    if (!strncmp(var, "raw3", 4)) {
        const char *f = var + 4;
        const int plain = strchr(f, 'p') != NULL, all = plain && !strpbrk(f, "mtsi");
        const int fZ = strchr(f, 'Z') != NULL, fE = strchr(f, 'E') != NULL, fQ = strchr(f, 'Q') != NULL;
        const VkMutableDescriptorTypeCreateInfoEXT *m = os[3]->pNext;
        uint32_t n = 0;
        for (uint32_t i = 0; i < os[3]->bindingCount; i++) {
            VkDescriptorSetLayoutBinding b = os[3]->pBindings[i];
            const VkMutableDescriptorTypeListEXT *l = b.descriptorType == VK_DESCRIPTOR_TYPE_MUTABLE_EXT && m ? &m->pMutableDescriptorTypeLists[i] : NULL;
            const VkDescriptorType base = l ? l->pDescriptorTypes[0] : b.descriptorType;
            int keep = b.binding == 640 || all || (strchr(f, 't') && base == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE) ||
                       (strchr(f, 's') && base == VK_DESCRIPTOR_TYPE_SAMPLER) || (strchr(f, 'i') && base == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE);
            if (!keep) continue;
            if (plain) b.descriptorType = base;
            nml[n] = !plain && l ? *l : (VkMutableDescriptorTypeListEXT){ 0, NULL };
            nb[n++] = b;
        }
        nmi = (VkMutableDescriptorTypeCreateInfoEXT){ VK_STRUCTURE_TYPE_MUTABLE_DESCRIPTOR_TYPE_CREATE_INFO_EXT, NULL, n, nml };
        n3 = (VkDescriptorSetLayoutCreateInfo){ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, m && !plain ? &nmi : NULL, 0, n, nb };
        G(CreateDescriptorSetLayout) G(CreatePipelineLayout)
        VkDescriptorSetLayout l3, sets[4] = { nvg_device_set_layout(D, NVG_LAYOUT_VERTEX), nvg_device_set_layout(D, NVG_LAYOUT_FRAGMENT),
                                              nvg_device_heap_layout(D), VK_NULL_HANDLE };
        if (CreateDescriptorSetLayout(dev, &n3, NULL, &l3)) FAIL("set 3 layout");
        sets[3] = l3;
        static VkDescriptorSetLayoutBinding zb; static VkDescriptorSetLayoutCreateInfo z0;
        if (fZ) {
            for (uint32_t i = 0; i < os[0]->bindingCount; i++) if (os[0]->pBindings[i].binding == 640) zb = os[0]->pBindings[i];
            z0 = (VkDescriptorSetLayoutCreateInfo){ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, 1, &zb };
            if (CreateDescriptorSetLayout(dev, &z0, NULL, &sets[0])) FAIL("set 0 layout");
            os[0] = &z0; raw_l0 = sets[0];
        }
        if (fE) {
            VkDescriptorSetLayoutCreateInfo le = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, 0, NULL };
            if (CreateDescriptorSetLayout(dev, &le, NULL, &sets[1]) || CreateDescriptorSetLayout(dev, &le, NULL, &sets[2])) FAIL("empty layouts");
        }
        VkPipelineLayoutCreateInfo plci = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, 4, sets, fQ ? 0 : 1, op };
        if (CreatePipelineLayout(dev, &plci, NULL, &ol)) FAIL("pipeline layout");
        os[3] = &n3; raw_l3 = l3;
    }
    VkDescriptorType t3 = VK_DESCRIPTOR_TYPE_MAX_ENUM, t0 = VK_DESCRIPTOR_TYPE_MAX_ENUM;
    for (uint32_t i = 0; i < os[3]->bindingCount; i++) if (os[3]->pBindings[i].binding == 640) t3 = os[3]->pBindings[i].descriptorType;
    for (uint32_t i = 0; i < os[0]->bindingCount; i++) if (os[0]->pBindings[i].binding == 640) t0 = os[0]->pBindings[i].descriptorType;
    printf("OBJCORE raw: set 0 table type %d, set 3 table type %d, set 0 %u bindings, set 3 %u\n", t0, t3, os[0]->bindingCount, os[3]->bindingCount);
    /* the pool: the layouts' own pNext (mutable lists) work for the pool sizes as NVGMetal's pools do */
    VkDescriptorPoolSize ps[8]; uint32_t nps = 0;
    VkMutableDescriptorTypeListEXT ml[8]; memset(ml, 0, sizeof ml);
    const VkMutableDescriptorTypeCreateInfoEXT *lm = os[0]->pNext ? os[0]->pNext : os[3]->pNext;
    for (int s = 0; s < 4; s += 3)
        for (uint32_t i = 0; i < os[s]->bindingCount; i++) {
            const VkDescriptorSetLayoutBinding *b = &os[s]->pBindings[i];
            const VkMutableDescriptorTypeCreateInfoEXT *m = os[s]->pNext;
            const VkMutableDescriptorTypeListEXT *l = b->descriptorType == VK_DESCRIPTOR_TYPE_MUTABLE_EXT && m ? &m->pMutableDescriptorTypeLists[i] : NULL;
            uint32_t k = 0;
            for (; k < nps; k++) if (ps[k].type == b->descriptorType && (!l || (ml[k].descriptorTypeCount == l->descriptorTypeCount &&
                                     !memcmp(ml[k].pDescriptorTypes, l->pDescriptorTypes, l->descriptorTypeCount * sizeof *l->pDescriptorTypes)))) break;
            if (k == nps) { if (nps == 8) FAIL("pool sizes"); ps[nps] = (VkDescriptorPoolSize){ b->descriptorType, 0 }; if (l) ml[nps] = *l; nps++; }
            ps[k].descriptorCount += b->descriptorCount;
        }
    VkMutableDescriptorTypeCreateInfoEXT pm = { VK_STRUCTURE_TYPE_MUTABLE_DESCRIPTOR_TYPE_CREATE_INFO_EXT, NULL, nps, ml };
    VkDescriptorPoolCreateInfo dpci = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, lm ? &pm : NULL, 0, 2, nps, ps };
    VkDescriptorPool dp; VkResult r;
    if ((r = CreateDescriptorPool(dev, &dpci, NULL, &dp))) FAIL("pool %d", r);
    VkDescriptorSetLayout sl[2] = { raw_l0 ? raw_l0 : nvg_device_set_layout(D, NVG_LAYOUT_VERTEX), raw_l3 ? raw_l3 : nvg_device_set_layout(D, NVG_LAYOUT_OBJECT) };
    VkDescriptorSetAllocateInfo dsai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, NULL, dp, 2, sl };
    VkDescriptorSet ds[2]; if ((r = AllocateDescriptorSets(dev, &dsai, ds))) FAIL("sets %d", r);
    struct nvg_buffer *out = NULL, *in = NULL, *in0 = NULL, *tab = NULL;
    if (nvg_buffer_create(D, 4096, NVG_STORAGE_SHARED, &out) || nvg_buffer_create(D, 4096, NVG_STORAGE_SHARED, &in) ||
        nvg_buffer_create(D, 4096, NVG_STORAGE_SHARED, &in0) || nvg_buffer_create(D, 4096, NVG_STORAGE_SHARED, &tab)) FAIL("buffers");
    memset(out->contents, 0, 4096); memset(tab->contents, 0, 4096);
    ((uint32_t *)in0->contents)[0] = 2; ((uint32_t *)in0->contents)[1] = 9;
    ((uint32_t *)in->contents)[0] = 2; ((uint32_t *)in->contents)[1] = 5;
    uint64_t *tv = tab->contents;   /* the mesh's table at 256 (entries 0 in0, 1 out), the object's at 768 (entry 0 in) */
    tv[32] = in0->address; tv[33] = out->address; tv[96] = in->address;
    VkDescriptorBufferInfo b0 = { tab->buffer, 0, 256 }, b3 = { tab->buffer, t3 == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC ? 0 : 768, 256 };
    VkWriteDescriptorSet w[2] = {
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, ds[0], 640, 0, 1, t0, NULL, &b0, NULL },
        { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, ds[1], 640, 0, 1, t3, NULL, &b3, NULL } };
    UpdateDescriptorSets(dev, 2, w, 0, NULL);
    VkPipelineShaderStageCreateInfo st[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_TASK_BIT_EXT, oc->task, "main", NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_MESH_BIT_EXT, oc->mesh, "main", NULL } };
    VkViewport vp = { 0, 0, 16, 16, 0, 1 }; VkRect2D sc = { { 0, 0 }, { 16, 16 } };
    VkPipelineViewportStateCreateInfo vs = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, NULL, 0, 1, &vp, 1, &sc };
    VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    rs.rasterizerDiscardEnable = VK_TRUE; rs.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineRenderingCreateInfo ri = { VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO };
    VkGraphicsPipelineCreateInfo gci = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &ri, 0, 2, st, NULL, NULL, NULL, &vs, &rs,
                                         &ms, NULL, NULL, NULL, ol, VK_NULL_HANDLE, 0, VK_NULL_HANDLE, -1 };
    G(CreateGraphicsPipelines)
    VkPipeline pipe; if ((r = CreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gci, NULL, &pipe))) FAIL("pipeline %d", r);
    uint32_t fam = nvg_device_caps(D)->queue_family;
    VkQueue q; GetDeviceQueue(dev, fam, 0, &q);
    VkCommandPoolCreateInfo cpci = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, 0, fam };
    VkCommandPool pool; if (CreateCommandPool(dev, &cpci, NULL, &pool)) FAIL("command pool");
    VkCommandBufferAllocateInfo cai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, pool, 0, 1 };
    VkCommandBuffer cmd; if (AllocateCommandBuffers(dev, &cai, &cmd)) FAIL("command buffer");
    VkFenceCreateInfo fci = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VkFence fence; if (CreateFence(dev, &fci, NULL, &fence)) FAIL("fence");
    VkCommandBufferBeginInfo cbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, NULL };
    BeginCommandBuffer(cmd, &cbi);
    VkRenderingInfo rinfo = { VK_STRUCTURE_TYPE_RENDERING_INFO, NULL, 0, { { 0, 0 }, { 16, 16 } }, 1, 0, 0, NULL, NULL, NULL };
    CmdBeginRendering(cmd, &rinfo);
    CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);
    const uint32_t d0 = 256, d3 = 768;
    CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, ol, 0, 1, &ds[0], t0 == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, &d0);
    CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, ol, 3, 1, &ds[1], t3 == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, &d3);
    if (t0 != VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC) FAIL("set 0 table not dynamic");
    if (!strcmp(var, "rawpush")) {
        const uint64_t ta = tab->address + 768;
        CmdPushConstants(cmd, ol, op->stageFlags, 40, 8, &ta);
    }
    CmdDrawMeshTasksEXT(cmd, 1, 1, 1);
    CmdEndRendering(cmd);
    VkMemoryBarrier hb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT };
    CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &hb, 0, NULL, 0, NULL);
    EndCommandBuffer(cmd);
    VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, 0, NULL, NULL, 1, &cmd, 0, NULL };
    signal(SIGALRM, on_alarm); alarm(20);
    if ((r = QueueSubmit(q, 1, &si, fence))) FAIL("submit %d", r);
    printf("OBJCORE committed raw\n");
    if ((r = WaitForFences(dev, 1, &fence, VK_TRUE, 15000000000ull))) { printf("OBJCORE FAIL raw hang (fence %d)\n", r); _exit(3); }
    alarm(0);
    const uint32_t *o = out->contents;
    int ok = o[0] == 0xC0DE0005u && o[1] == 0xC0DE0005u && o[2] == 0;
    printf("OBJCORE raw out %08x %08x %08x (want c0de0005 c0de0005 0; 9 = set 0's)\n", o[0], o[1], o[2]);
    printf("OBJCORE %s %s\n", ok ? "PASS" : "FAIL", var);
    return ok ? 0 : 1;
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 3) { printf("usage: object_core <ICD library> <table|const|table0>\n"); return 2; }
    var = argv[2];
    const int tconst = !strcmp(var, "const"), t0 = !strcmp(var, "table0");
    const int raw = !strncmp(var, "raw", 3);
    if (!tconst && !t0 && !raw && strcmp(var, "table")) FAIL("unknown variant");
    void *h = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!h) FAIL("dlopen %s", dlerror());
    VkResult (*neg)(uint32_t *) = (VkResult (*)(uint32_t *))dlsym(h, "vk_icdNegotiateLoaderICDInterfaceVersion");
    PFN_icd_gipa gipa = (PFN_icd_gipa)dlsym(h, "vk_icdGetInstanceProcAddr");
    uint32_t ver = 5;
    if (!neg || !gipa || neg(&ver)) FAIL("ICD exports");
    const int any = getenv("OBJCORE_ANY_DEVICE") && atoi(getenv("OBJCORE_ANY_DEVICE"));
    struct nvg_device_info info = { (PFN_vkGetInstanceProcAddr)gipa, any ? 0 : 0x10de, 0, "xnu-nvg-object-core", NULL, 0 };
    char why[256];
    if (!(D = nvg_device_create(&info, why, sizeof why))) FAIL("nvg_device_create: %s", why);
    printf("OBJCORE device %s mesh_layout %u task_stage %u\n", nvg_device_caps(D)->props.deviceName,
           nvg_device_caps(D)->mesh_layout, nvg_device_caps(D)->task_stage);
    if (!nvg_device_caps(D)->task_stage) FAIL("no task stage (NVG_MESH=1?)");
    VkResult vr;
    struct nvg_cq *Q = nvg_cq_create(nvg_device_queue(D), 0, &vr);
    if (!Q) FAIL("queue %d", vr);
    PFN_vkCreateShaderModule csm = (PFN_vkCreateShaderModule)nvg_device_gdpa(D)(nvg_device_vk(D), "vkCreateShaderModule");
    struct obj_ctx oc = { 0 };
    const int tpush = !strcmp(var, "rawpush");   /* raw with the task's table address in push bytes 40-47 (oc_push.task) */
    VkShaderModuleCreateInfo ti = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0,
        tconst ? sizeof oc_const_task_spv : tpush ? sizeof oc_push_task_spv : sizeof oc_table_task_spv,
        tconst ? oc_const_task_spv : tpush ? oc_push_task_spv : oc_table_task_spv };
    VkShaderModuleCreateInfo mi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof oc_mesh_mesh_spv, oc_mesh_mesh_spv };
    if (csm(nvg_device_vk(D), &ti, NULL, &oc.task) || csm(nvg_device_vk(D), &mi, NULL, &oc.mesh)) FAIL("shader modules");
    if (raw) return raw_draw(&oc, var);
    struct nvg_render_pipeline_desc pd;
    memset(&pd, 0, sizeof pd);
    pd.samples = 1; pd.rasterization = 0; pd.has_fragment = 0; pd.mesh = 1; pd.object = 1;
    struct nvg_render_pipeline *p = NULL;
    if (nvg_render_mesh_pipeline_create(D, &pd, build_obj, &oc, &p, why, sizeof why) || !p) FAIL("pipeline: %s", why);
    struct nvg_buffer *out = NULL, *in = NULL, *in0 = NULL, *in1 = NULL;
    if (nvg_buffer_create(D, 4096, NVG_STORAGE_SHARED, &out) || nvg_buffer_create(D, 4096, NVG_STORAGE_SHARED, &in) ||
        nvg_buffer_create(D, 4096, NVG_STORAGE_SHARED, &in0) || nvg_buffer_create(D, 4096, NVG_STORAGE_SHARED, &in1)) FAIL("buffers");
    ((uint32_t *)in0->contents)[0] = 2; ((uint32_t *)in0->contents)[1] = 9;
    ((uint32_t *)in1->contents)[0] = 2; ((uint32_t *)in1->contents)[1] = 11;
    memset(out->contents, 0, 4096);
    ((uint32_t *)in->contents)[0] = t0 ? 0 : 2; ((uint32_t *)in->contents)[1] = 5;
    signal(SIGALRM, on_alarm); alarm(20);
    struct nvg_cmd *c = nvg_cmd_create(D, Q);
    struct nvg_render_pass_desc pp;
    memset(&pp, 0, sizeof pp);
    pp.width = 16; pp.height = 16; pp.default_samples = 1;
    if (nvg_render_begin(c, &pp, why, sizeof why)) FAIL("render_begin: %s", why);
    nvg_render_set_pipeline(c, p);
    nvg_render_set_buffer(c, NVG_RENDER_STAGE_VERTEX, 0, in0, 0);
    nvg_render_set_buffer(c, NVG_RENDER_STAGE_VERTEX, 1, out, 0);   /* the mesh function's [[buffer(1)]] */
    nvg_render_set_buffer(c, NVG_RENDER_STAGE_FRAGMENT, 0, in1, 0);
    nvg_render_set_buffer(c, NVG_RENDER_STAGE_OBJECT, 0, in, 0);
    const uint32_t g[3] = { 1, 1, 1 }, l[3] = { 1, 1, 1 }, ol[3] = { 1, 1, 1 };
    if (nvg_render_draw_mesh(c, g, l, ol)) FAIL("draw_mesh: %s", nvg_cmd_error_text(c));
    nvg_render_end(c);
    if (nvg_cmd_error(c)) FAIL("command buffer: %s", nvg_cmd_error_text(c));
    struct nvg_cb *cb = nvg_cmd_cb(c);
    nvg_cb_retain(cb);
    if (nvg_cb_commit(cb)) FAIL("commit");
    nvg_cmd_release(c);
    printf("OBJCORE committed %s (builds %u)\n", var, oc.builds);
    nvg_cb_wait_completed(cb);
    alarm(0);
    int st = nvg_cb_status(cb);
    nvg_cb_release(cb);
    const uint32_t *o = out->contents;
    const uint32_t want0 = tconst ? 0xC0DE0007u : t0 ? 0 : 0xC0DE0005u, want1 = tconst ? 0xC0DE0007u : t0 ? 0 : 0xC0DE0005u;
    printf("OBJCORE %s status %d out %08x %08x %08x (want %08x %08x 0)\n", var, st, o[0], o[1], o[2], want0, want1);
    int ok = st == NVG_CB_COMPLETED && o[0] == want0 && o[1] == want1 && o[2] == 0;
    printf("OBJCORE %s %s\n", ok ? "PASS" : "FAIL", var);
    return ok ? 0 : 1;
}
