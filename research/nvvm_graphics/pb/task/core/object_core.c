/* object_core (M11, 15-dic): NVGMetal's object draws hang the GPU (Xid 109) once the task reads its table, while the driver's own
 * task + mesh with resources draws (task_baseline, ronda 36) and our task NVuc inside the driver's pipeline draws (ronda 40).
 * This probe keeps NVGMetal's device, object layout and render encoder (metal/core: nvg_device, nvg_render) and takes our
 * compiler out: the driver compiles the task (GLSL reading set 3's table, oc_table.task, or nothing, oc_const.task) and the mesh
 * (stores 0xC0DE0000 + payload at [[buffer(1)]][group] of set 0's table, no primitives, rasterization off).
 * The vertex/mesh [[buffer(0)]] holds { 2, 9 } and the fragment's { 2, 11 }: the code tells which table the task saw
 * (5 its own, set 3; 9 set 0's; 11 set 1's; 0 none).
 * usage: NVG_MESH=1 object_core <ICD library> <table|const|table0>   (table0: the task's buffer says 0 groups)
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

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 3) { printf("usage: object_core <ICD library> <table|const|table0>\n"); return 2; }
    var = argv[2];
    const int tconst = !strcmp(var, "const"), t0 = !strcmp(var, "table0");
    if (!tconst && !t0 && strcmp(var, "table")) FAIL("unknown variant");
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
    VkShaderModuleCreateInfo ti = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0,
        tconst ? sizeof oc_const_task_spv : sizeof oc_table_task_spv, tconst ? oc_const_task_spv : oc_table_task_spv };
    VkShaderModuleCreateInfo mi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, sizeof oc_mesh_mesh_spv, oc_mesh_mesh_spv };
    if (csm(nvg_device_vk(D), &ti, NULL, &oc.task) || csm(nvg_device_vk(D), &mi, NULL, &oc.mesh)) FAIL("shader modules");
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
