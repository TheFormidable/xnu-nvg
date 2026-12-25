/* Stage 146 physical probe: the optional libcuda.so.1 module on the RTX 5050.
 *
 *   P0  load the facade; the optional module must be "deferred" (manifest parsed, library not read).
 *   P1  instance, physical device, full device-extension list and feature structs (FEATURES lines,
 *       decoded offline by decode_probe_features.py). Optional state recorded after the queries.
 *   P2  a device WITHOUT ray tracing or NVX: libcuda must still be "deferred" with 0 triggers.
 *   P3  a device with VK_KHR_acceleration_structure + VK_KHR_ray_query (+ deferred host operations).
 *   P4  one BLAS (one triangle), one TLAS, a compute shader that casts 256 rays with rayQuery;
 *       every hit/miss and every hit distance is checked against the CPU's own answer.
 *   P5  a device with VK_NVX_binary_import + VK_NVX_image_view_handle (what NGX/DLSS needs); a PTX
 *       kernel through vkCreateCuModuleNVX writes 1024 words that are checked on the CPU.
 * Nothing is reported as available unless it ran: a refused device prints the VkResult and the
 * module's own state and error. Exit 0 all passed, 4 a capability was refused (honest result),
 * 3 GPU state uncertain (submit/fence failure, objects deliberately not freed), 2 setup failure.
 *   P6  a device with VK_KHR_ray_tracing_pipeline: the same BLAS/TLAS and the same 256 rays, cast by a raygen
 *       shader through a shader binding table (miss and closest-hit write the payload); checked the same way.
 *       Its SPIR-V is read from NVG_PROBE_RTPIPE=dir (rgen.spv, rmiss.spv, rchit.spv); without it P6 is skipped.
 *   P7  NVML 620.70.06 as the guest's libnvidia-ml.so.1, the exact calls NGX core makes before it accepts a GPU
 *       (nvmlInitWithFlags, the export table 6c3efec4..., count, handle, architecture, entry +0x808 chip id).
 *   Pc  (only when NVG_PROBE_PHASES names it) CUDA driver API through the guest's libcuda.so.1: the PTX kernel of P5,
 *       launched NVG_CUDA_REPEAT times (default 64) on the primary context, first with CU_CTX_SCHED_AUTO, then with
 *       CU_CTX_SCHED_BLOCKING_SYNC, each submit -> cuStreamSynchronize timed on the CPU and with CUDA events on the GPU,
 *       and the words checked. Measures how libcuda waits for its work (2508c38b:docs/historico/fence-latency.md).
 * NVG_PROBE_PHASES=0123 (default all) limits the phases: 3 covers P3+P4, 4 covers P5, 5 covers P6, 6 covers P7.
 * NVG_NVX_REPEAT=N (1..1000) re-records and resubmits P5's kernel N times, each submit -> fence printed. */
#define VK_NO_PROTOTYPES
#define VK_ENABLE_BETA_EXTENSIONS
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/sysctl.h>
#include <libproc.h>
#include <sys/proc_info.h>
#include <sys/socket.h>
#include <mach/mach.h>
#include "rt_probe_spv.h"
#include "cuda_sm120_cubin.h"

typedef PFN_vkVoidFunction (*PFN_icd_gipa)(VkInstance, const char *);
static PFN_icd_gipa gipa;
static int (*optional_state)(char *, size_t);
static VkInstance inst;
static PFN_vkGetDeviceProcAddr gdpa;
static const char *phases = "0123456";
static int want(char p) { return strchr(phases, p) != NULL; }
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
/* Stage 149 diagnostics (NVG_FENCE_MARKS=1): the NVRM fence counters (read-only sysctls of the reference driver NVRM) at each
 * phase boundary, printed as the ones that moved since the previous mark, so a given-up hold can be placed in time. */
static const char *const fence_names[] = { "nvrm_fence_wait_timeout", "nvrm_fence_wait_dead", "nvrm_fence_wait_budget",
    "nvrm_fence_expired_gpu", "nvrm_fence_expired_cpu", "nvrm_fence_expired_penalty", "nvrm_fence_strikes",
    "nvrm_fence_wait_ge100ms", "nvrm_fence_wait_lt100ms", "nvrm_fence_wait_max_us", "nvrm_fence_pid_gone", "nvrm_fence_opens",
    "nvrm_fence_chan_adds", "nvrm_fence_owners_distrusted", "nvrm_xid_count" };
#define FENCE_N (sizeof fence_names / sizeof *fence_names)
static long long fence_prev[FENCE_N]; static int fence_init;
static void fence_mark(const char *label) {
    static int on = -1; if (on < 0) on = getenv("NVG_FENCE_MARKS") && !strcmp(getenv("NVG_FENCE_MARKS"), "1");
    if (!on) return;
    char line[2048]; size_t used = 0; line[0] = 0;
    for (unsigned i = 0; i < FENCE_N; i++) {
        char n[96]; long long v = -1; size_t len = sizeof v; snprintf(n, sizeof n, "debug.%s", fence_names[i]);
        if (sysctlbyname(n, &v, &len, NULL, 0)) v = -1;
        if (fence_init && v != fence_prev[i] && used < sizeof line - 96)
            used += (size_t)snprintf(line + used, sizeof line - used, " %s=%lld(%+lld)", fence_names[i] + 5, v, v - fence_prev[i]);
        fence_prev[i] = v;
    }
    printf("FENCE_MARK %s t=%.1f%s\n", label, now_ms(), fence_init ? (used ? line : " unchanged") : " baseline");
    fflush(stdout); fence_init = 1;
}
static void show_optional(const char *when) {
    char s[24576] = "?"; optional_state(s, sizeof s);
    printf("OPTIONAL %s %s\n", when, s); fflush(stdout);
}
static int optional_is(const char *state) {
    char s[24576] = "", want_s[64]; optional_state(s, sizeof s);
    snprintf(want_s, sizeof want_s, "\"state\":\"%s\"", state);
    char *o = strstr(s, "\"slot\":\"libcuda\""), *end = o ? strchr(o, '}') : NULL;   /* libcuda's own object */
    if (!o || !end) return 0;
    *end = 0; return strstr(o, want_s) != NULL;
}
#define I(name) PFN_##name name = (PFN_##name)gipa(inst, #name); if (!name) { printf("RT_PROBE FAIL missing %s\n", #name); return 2; }
#define D(name) PFN_##name name = (PFN_##name)gdpa(dev, #name); if (!name) { printf("RT_PROBE FAIL missing %s\n", #name); return 2; }

/* ---- feature dump: every VkBool32 after sType/pNext, as a 0/1 string in declaration order ---- */
static void dump_bools(const char *name, const void *s, size_t size) {
    const VkBool32 *b = (const VkBool32 *)((const char *)s + 16);
    size_t n = (size - 16) / sizeof(VkBool32);
    printf("FEATURES %s ", name);
    for (size_t i = 0; i < n; i++) putchar(b[i] ? '1' : '0');
    putchar('\n');
}

/* ---- small memory helpers ---- */
static VkPhysicalDeviceMemoryProperties mp;
static uint32_t mem_type(uint32_t bits, VkMemoryPropertyFlags want_f, VkMemoryPropertyFlags avoid) {
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
        if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & want_f) == want_f && !(mp.memoryTypes[i].propertyFlags & avoid)) return i;
    return UINT32_MAX;
}
struct buf { VkBuffer b; VkDeviceMemory m; void *map; VkDeviceAddress addr; VkDeviceSize size; };
static int make_buf(VkDevice dev, struct buf *o, VkDeviceSize size, VkBufferUsageFlags usage, int host) {
    D(vkCreateBuffer) D(vkGetBufferMemoryRequirements) D(vkAllocateMemory) D(vkBindBufferMemory) D(vkMapMemory)
    PFN_vkGetBufferDeviceAddress gba = (PFN_vkGetBufferDeviceAddress)gdpa(dev, "vkGetBufferDeviceAddress");
    memset(o, 0, sizeof *o); o->size = size;
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, size, usage, VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
    if (vkCreateBuffer(dev, &bi, NULL, &o->b)) return 2;
    VkMemoryRequirements req; vkGetBufferMemoryRequirements(dev, o->b, &req);
    uint32_t t = host ? mem_type(req.memoryTypeBits, 6, 0) : mem_type(req.memoryTypeBits, 1, 0);
    if (t == UINT32_MAX) return 2;
    VkMemoryAllocateFlagsInfo fi = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, NULL, VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT, 0 };
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, (usage & VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT) ? &fi : NULL, req.size, t };
    if (vkAllocateMemory(dev, &ai, NULL, &o->m) || vkBindBufferMemory(dev, o->b, o->m, 0)) return 2;
    if (host && vkMapMemory(dev, o->m, 0, size, 0, &o->map)) return 2;
    if ((usage & VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT) && gba) {
        VkBufferDeviceAddressInfo dai = { VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, NULL, o->b };
        o->addr = gba(dev, &dai);
    }
    return 0;
}
static void free_buf(VkDevice dev, struct buf *o) {
    PFN_vkDestroyBuffer db = (PFN_vkDestroyBuffer)gdpa(dev, "vkDestroyBuffer");
    PFN_vkFreeMemory fm = (PFN_vkFreeMemory)gdpa(dev, "vkFreeMemory");
    if (o->b) db(dev, o->b, NULL);
    if (o->m) fm(dev, o->m, NULL);
}
/* one-shot submit; a failure leaves GPU state unknown: exit 3 without freeing anything */
static void submit_wait(VkDevice dev, VkQueue q, VkCommandBuffer cmd, const char *what) {
    PFN_vkCreateFence cf = (PFN_vkCreateFence)gdpa(dev, "vkCreateFence");
    PFN_vkQueueSubmit qs = (PFN_vkQueueSubmit)gdpa(dev, "vkQueueSubmit");
    PFN_vkWaitForFences wf = (PFN_vkWaitForFences)gdpa(dev, "vkWaitForFences");
    PFN_vkDestroyFence df = (PFN_vkDestroyFence)gdpa(dev, "vkDestroyFence");
    VkFenceCreateInfo fci = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VkFence f; VkResult r = cf(dev, &fci, NULL, &f);
    VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, 0, NULL, NULL, 1, &cmd, 0, NULL };
    double t0 = now_ms();
    if (r || (r = qs(q, 1, &si, f))) { printf("RT_PROBE UNCERTAIN %s submit %d\n", what, r); fflush(stdout); _exit(3); }
    if ((r = wf(dev, 1, &f, VK_TRUE, 5000000000ull))) { printf("RT_PROBE UNCERTAIN %s fence %d\n", what, r); fflush(stdout); _exit(3); }
    printf("%s: submit -> fence %.2f ms\n", what, now_ms() - t0);
    df(dev, f, NULL);
}

static VkPhysicalDevice pd; static uint32_t fam;
static int create_device(const char *const *exts, uint32_t n, const void *features, VkDevice *out, VkResult *res) {
    PFN_vkCreateDevice cd = (PFN_vkCreateDevice)gipa(inst, "vkCreateDevice");
    float prio = 1; VkDeviceQueueCreateInfo qci = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, fam, 1, &prio };
    VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, features, 0, 1, &qci, 0, NULL, n, exts, NULL };
    double t0 = now_ms();
    *out = VK_NULL_HANDLE; *res = cd(pd, &dci, NULL, out);
    printf("vkCreateDevice(%u extensions) -> %d in %.1f ms\n", n, *res, now_ms() - t0); fflush(stdout);
    return *res == VK_SUCCESS && *out;
}

/* ---------------- P3+P4: acceleration structures and ray queries ---------------- */
static int inside(double x, double y) {   /* triangle (-0.5,-0.5) (0.5,-0.5) (0,0.5); 0 out, 1 in, -1 too close to call */
    double ax = -0.5, ay = -0.5, bx = 0.5, by = -0.5, cx = 0, cy = 0.5;
    double e0 = (bx - ax) * (y - ay) - (by - ay) * (x - ax), e1 = (cx - bx) * (y - by) - (cy - by) * (x - bx), e2 = (ax - cx) * (y - cy) - (ay - cy) * (x - cx);
    double m = fmin(fabs(e0), fmin(fabs(e1), fabs(e2)));
    if (m < 1e-3) return -1;
    return (e0 > 0 && e1 > 0 && e2 > 0) || (e0 < 0 && e1 < 0 && e2 < 0);
}
static uint32_t *read_spv(const char *dir, const char *name, size_t *len) {
    char path[1024]; snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    static uint32_t store[3][16384]; static int used; uint32_t *b = used < 3 ? store[used++] : NULL;
    size_t n = b ? fread(b, 1, sizeof store[0], f) : 0; int whole = feof(f); fclose(f);
    if (!b || !n || n % 4 || !whole || b[0] != 0x07230203u) return NULL;
    *len = n; return b;
}
/* rtp 0: ray query from a compute shader (P3+P4); rtp 1: VK_KHR_ray_tracing_pipeline (P6) */
static int ray_tracing(int rtp) {
    const char *tag = rtp ? "RT_PIPELINE" : "RAY_QUERY";
    uint32_t *spv[3] = { NULL, NULL, NULL }; size_t spv_len[3] = { 0, 0, 0 };
    if (rtp) {
        const char *dir = getenv("NVG_PROBE_RTPIPE"), *names[3] = { "rgen.spv", "rmiss.spv", "rchit.spv" };
        if (!dir) { printf("RT_PROBE RT_PIPELINE SKIPPED (no NVG_PROBE_RTPIPE)\n"); return 0; }
        for (int k = 0; k < 3; k++) if (!(spv[k] = read_spv(dir, names[k], &spv_len[k]))) { printf("RT_PROBE FAIL SPIR-V %s/%s\n", dir, names[k]); return 2; }
    }
    VkPhysicalDeviceAccelerationStructureFeaturesKHR asf = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR, NULL, VK_TRUE };
    VkPhysicalDeviceRayQueryFeaturesKHR rqf = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR, &asf, VK_TRUE };
    VkPhysicalDeviceRayTracingPipelineFeaturesKHR rpf = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_FEATURES_KHR, &asf, VK_TRUE };
    VkPhysicalDeviceVulkan12Features v12 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, rtp ? (void *)&rpf : (void *)&rqf };
    v12.bufferDeviceAddress = VK_TRUE;
    VkPhysicalDeviceFeatures2 f2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &v12 };
    const char *exts[] = { "VK_KHR_acceleration_structure", rtp ? "VK_KHR_ray_tracing_pipeline" : "VK_KHR_ray_query", "VK_KHR_deferred_host_operations" };
    VkDevice dev; VkResult r;
    show_optional(rtp ? "before_rtp_device" : "before_rt_device");
    int ok = create_device(exts, 3, &f2, &dev, &r);
    show_optional(rtp ? "after_rtp_device" : "after_rt_device");
    if (!ok) { printf("RT_PROBE %s_REFUSED vkCreateDevice %d\n", rtp ? "RT_PIPELINE" : "RT", r); return 4; }
    gdpa = (PFN_vkGetDeviceProcAddr)gipa(inst, "vkGetDeviceProcAddr");
    D(vkGetDeviceQueue) D(vkCreateCommandPool) D(vkAllocateCommandBuffers) D(vkBeginCommandBuffer) D(vkEndCommandBuffer)
    D(vkCmdPipelineBarrier) D(vkCreateAccelerationStructureKHR) D(vkGetAccelerationStructureBuildSizesKHR)
    D(vkCmdBuildAccelerationStructuresKHR) D(vkGetAccelerationStructureDeviceAddressKHR) D(vkDestroyAccelerationStructureKHR)
    D(vkCreateShaderModule) D(vkCreateDescriptorSetLayout) D(vkCreatePipelineLayout) D(vkCreateComputePipelines)
    D(vkCreateDescriptorPool) D(vkAllocateDescriptorSets) D(vkUpdateDescriptorSets) D(vkCmdBindPipeline) D(vkCmdBindDescriptorSets)
    D(vkCmdDispatch) D(vkDestroyPipeline) D(vkDestroyPipelineLayout) D(vkDestroyDescriptorSetLayout) D(vkDestroyDescriptorPool)
    D(vkDestroyShaderModule) D(vkDestroyCommandPool) D(vkDestroyDevice)
    VkPhysicalDeviceAccelerationStructurePropertiesKHR asp = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR };
    VkPhysicalDeviceRayTracingPipelinePropertiesKHR rpp = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_PROPERTIES_KHR };
    asp.pNext = &rpp;
    VkPhysicalDeviceProperties2 p2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &asp };
    ((PFN_vkGetPhysicalDeviceProperties2)gipa(inst, "vkGetPhysicalDeviceProperties2"))(pd, &p2);
    printf("as_props maxGeometryCount=%llu maxInstanceCount=%llu maxPrimitiveCount=%llu scratchAlign=%u\n", (unsigned long long)asp.maxGeometryCount,
           (unsigned long long)asp.maxInstanceCount, (unsigned long long)asp.maxPrimitiveCount, asp.minAccelerationStructureScratchOffsetAlignment);
    if (rtp) printf("rtp_props handleSize=%u handleAlign=%u baseAlign=%u maxRecursion=%u\n", rpp.shaderGroupHandleSize,
                    rpp.shaderGroupHandleAlignment, rpp.shaderGroupBaseAlignment, rpp.maxRayRecursionDepth);
    VkQueue q; vkGetDeviceQueue(dev, fam, 0, &q);
    const VkBufferUsageFlags in_use = VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    struct buf vb, ib, blas_mem, tlas_mem, scratch, out;
    if (make_buf(dev, &vb, 36, in_use, 1)) { printf("RT_PROBE FAIL vertex buffer\n"); return 2; }
    const float verts[9] = { -0.5f, -0.5f, 0, 0.5f, -0.5f, 0, 0, 0.5f, 0 };
    memcpy(vb.map, verts, sizeof verts);
    /* BLAS */
    VkAccelerationStructureGeometryKHR g = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR };
    g.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR; g.flags = VK_GEOMETRY_OPAQUE_BIT_KHR;
    g.geometry.triangles = (VkAccelerationStructureGeometryTrianglesDataKHR){ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR, NULL,
        VK_FORMAT_R32G32B32_SFLOAT, { .deviceAddress = vb.addr }, 12, 2, VK_INDEX_TYPE_NONE_KHR, { 0 }, { 0 } };
    VkAccelerationStructureBuildGeometryInfoKHR bg = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR };
    bg.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR; bg.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
    bg.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR; bg.geometryCount = 1; bg.pGeometries = &g;
    uint32_t one = 1;
    VkAccelerationStructureBuildSizesInfoKHR bs = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR };
    vkGetAccelerationStructureBuildSizesKHR(dev, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &bg, &one, &bs);
    /* TLAS sizes (one instance) */
    if (make_buf(dev, &ib, sizeof(VkAccelerationStructureInstanceKHR), in_use, 1)) { printf("RT_PROBE FAIL instance buffer\n"); return 2; }
    VkAccelerationStructureGeometryKHR tg = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR };
    tg.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR; tg.flags = VK_GEOMETRY_OPAQUE_BIT_KHR;
    tg.geometry.instances = (VkAccelerationStructureGeometryInstancesDataKHR){ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR, NULL, VK_FALSE, { .deviceAddress = ib.addr } };
    VkAccelerationStructureBuildGeometryInfoKHR tgi = bg;
    tgi.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR; tgi.pGeometries = &tg;
    VkAccelerationStructureBuildSizesInfoKHR ts = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR };
    vkGetAccelerationStructureBuildSizesKHR(dev, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &tgi, &one, &ts);
    printf("build sizes blas=%llu/%llu tlas=%llu/%llu\n", (unsigned long long)bs.accelerationStructureSize, (unsigned long long)bs.buildScratchSize,
           (unsigned long long)ts.accelerationStructureSize, (unsigned long long)ts.buildScratchSize);
    const VkBufferUsageFlags as_use = VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    VkDeviceSize align = asp.minAccelerationStructureScratchOffsetAlignment ? asp.minAccelerationStructureScratchOffsetAlignment : 256;
    VkDeviceSize sblas = (bs.buildScratchSize + align - 1) / align * align;
    if (make_buf(dev, &blas_mem, bs.accelerationStructureSize, as_use, 0) || make_buf(dev, &tlas_mem, ts.accelerationStructureSize, as_use, 0) ||
        make_buf(dev, &scratch, sblas + ts.buildScratchSize + align, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, 0) ||
        make_buf(dev, &out, 256 * 8, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, 1)) { printf("RT_PROBE FAIL device-local buffers\n"); return 2; }
    memset(out.map, 0xab, 256 * 8);
    VkAccelerationStructureKHR blas, tlas;
    VkAccelerationStructureCreateInfoKHR aci = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR, NULL, 0, blas_mem.b, 0, bs.accelerationStructureSize, VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, 0 };
    if ((r = vkCreateAccelerationStructureKHR(dev, &aci, NULL, &blas))) { printf("RT_PROBE FAIL create BLAS %d\n", r); return 2; }
    aci.buffer = tlas_mem.b; aci.size = ts.accelerationStructureSize; aci.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
    if ((r = vkCreateAccelerationStructureKHR(dev, &aci, NULL, &tlas))) { printf("RT_PROBE FAIL create TLAS %d\n", r); return 2; }
    VkAccelerationStructureDeviceAddressInfoKHR dai = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR, NULL, blas };
    VkAccelerationStructureInstanceKHR inst_rec = { { { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } } }, 0, 0xff, 0,
        VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR, vkGetAccelerationStructureDeviceAddressKHR(dev, &dai) };
    memcpy(ib.map, &inst_rec, sizeof inst_rec);
    VkDeviceAddress sbase = (scratch.addr + align - 1) / align * align;
    bg.dstAccelerationStructure = blas; bg.scratchData.deviceAddress = sbase;
    tgi.dstAccelerationStructure = tlas; tgi.scratchData.deviceAddress = sbase + sblas;
    /* pipeline */
    const VkShaderStageFlags stage = rtp ? VK_SHADER_STAGE_RAYGEN_BIT_KHR : VK_SHADER_STAGE_COMPUTE_BIT;
    const VkPipelineStageFlags pstage = rtp ? VK_PIPELINE_STAGE_RAY_TRACING_SHADER_BIT_KHR : VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
    const VkPipelineBindPoint bind = rtp ? VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR : VK_PIPELINE_BIND_POINT_COMPUTE;
    VkShaderModule sm[3] = { VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE }; double t0 = now_ms();
    for (int k = 0; k < (rtp ? 3 : 1); k++) {
        VkShaderModuleCreateInfo smi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, rtp ? spv_len[k] : sizeof rt_probe_spv, rtp ? spv[k] : rt_probe_spv };
        if ((r = vkCreateShaderModule(dev, &smi, NULL, &sm[k]))) { printf("RT_PROBE FAIL shader module %d %d\n", k, r); return 2; }
    }
    VkDescriptorSetLayoutBinding lb[2] = { { 0, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1, stage, NULL },
                                           { 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, stage, NULL } };
    VkDescriptorSetLayoutCreateInfo dli = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, 2, lb };
    VkDescriptorSetLayout dsl; vkCreateDescriptorSetLayout(dev, &dli, NULL, &dsl);
    VkPipelineLayoutCreateInfo pli = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, 1, &dsl, 0, NULL };
    VkPipelineLayout pl; vkCreatePipelineLayout(dev, &pli, NULL, &pl);
    VkPipeline pipe;
    PFN_vkCmdTraceRaysKHR trace = NULL; struct buf sbt; memset(&sbt, 0, sizeof sbt);
    VkStridedDeviceAddressRegionKHR rg_r = { 0 }, ms_r = { 0 }, hit_r = { 0 }, call_r = { 0 };
    if (!rtp) {
        VkComputePipelineCreateInfo cpi = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, NULL, 0,
            { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_COMPUTE_BIT, sm[0], "main", NULL }, pl, VK_NULL_HANDLE, -1 };
        if ((r = vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1, &cpi, NULL, &pipe))) { printf("RT_PROBE FAIL ray-query pipeline %d\n", r); return 2; }
        printf("ray-query pipeline compiled in %.1f ms\n", now_ms() - t0);
    } else {
        D(vkCreateRayTracingPipelinesKHR) D(vkGetRayTracingShaderGroupHandlesKHR) D(vkCmdTraceRaysKHR)
        trace = vkCmdTraceRaysKHR;
        VkPipelineShaderStageCreateInfo st[3] = {
            { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_RAYGEN_BIT_KHR, sm[0], "main", NULL },
            { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_MISS_BIT_KHR, sm[1], "main", NULL },
            { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR, sm[2], "main", NULL } };
        VkRayTracingShaderGroupCreateInfoKHR gr[3] = {
            { VK_STRUCTURE_TYPE_RAY_TRACING_SHADER_GROUP_CREATE_INFO_KHR, NULL, VK_RAY_TRACING_SHADER_GROUP_TYPE_GENERAL_KHR, 0, VK_SHADER_UNUSED_KHR, VK_SHADER_UNUSED_KHR, VK_SHADER_UNUSED_KHR, NULL },
            { VK_STRUCTURE_TYPE_RAY_TRACING_SHADER_GROUP_CREATE_INFO_KHR, NULL, VK_RAY_TRACING_SHADER_GROUP_TYPE_GENERAL_KHR, 1, VK_SHADER_UNUSED_KHR, VK_SHADER_UNUSED_KHR, VK_SHADER_UNUSED_KHR, NULL },
            { VK_STRUCTURE_TYPE_RAY_TRACING_SHADER_GROUP_CREATE_INFO_KHR, NULL, VK_RAY_TRACING_SHADER_GROUP_TYPE_TRIANGLES_HIT_GROUP_KHR, VK_SHADER_UNUSED_KHR, 2, VK_SHADER_UNUSED_KHR, VK_SHADER_UNUSED_KHR, NULL } };
        VkRayTracingPipelineCreateInfoKHR rci = { VK_STRUCTURE_TYPE_RAY_TRACING_PIPELINE_CREATE_INFO_KHR, NULL, 0, 3, st, 3, gr, 1, NULL, NULL, NULL, pl, VK_NULL_HANDLE, -1 };
        if ((r = vkCreateRayTracingPipelinesKHR(dev, VK_NULL_HANDLE, VK_NULL_HANDLE, 1, &rci, NULL, &pipe))) { printf("RT_PROBE FAIL ray-tracing pipeline %d\n", r); return 2; }
        printf("ray-tracing pipeline compiled in %.1f ms\n", now_ms() - t0);
        /* shader binding table: one region per group, each at a shaderGroupBaseAlignment boundary */
        uint32_t hs = rpp.shaderGroupHandleSize, ha = rpp.shaderGroupHandleAlignment ? rpp.shaderGroupHandleAlignment : 1;
        VkDeviceSize ba = rpp.shaderGroupBaseAlignment ? rpp.shaderGroupBaseAlignment : 64, stride = (hs + ha - 1) / ha * ha;
        if (!hs || hs > 64 || stride > ba) { printf("RT_PROBE FAIL SBT properties\n"); return 2; }
        unsigned char handles[3 * 64];
        if ((r = vkGetRayTracingShaderGroupHandlesKHR(dev, pipe, 0, 3, 3 * hs, handles))) { printf("RT_PROBE FAIL group handles %d\n", r); return 2; }
        if (make_buf(dev, &sbt, 4 * ba, VK_BUFFER_USAGE_SHADER_BINDING_TABLE_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, 1) || !sbt.addr) { printf("RT_PROBE FAIL SBT buffer\n"); return 2; }
        VkDeviceAddress sb = (sbt.addr + ba - 1) / ba * ba;
        memset(sbt.map, 0, 4 * ba);
        for (int k = 0; k < 3; k++) memcpy((unsigned char *)sbt.map + (sb - sbt.addr) + k * ba, handles + k * hs, hs);
        rg_r = (VkStridedDeviceAddressRegionKHR){ sb, stride, stride };
        ms_r = (VkStridedDeviceAddressRegionKHR){ sb + ba, stride, stride };
        hit_r = (VkStridedDeviceAddressRegionKHR){ sb + 2 * ba, stride, stride };
    }
    VkDescriptorPoolSize ps[2] = { { VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1 }, { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1 } };
    VkDescriptorPoolCreateInfo dpi = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, NULL, 0, 1, 2, ps };
    VkDescriptorPool dp; vkCreateDescriptorPool(dev, &dpi, NULL, &dp);
    VkDescriptorSetAllocateInfo dsai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, NULL, dp, 1, &dsl };
    VkDescriptorSet ds; if (vkAllocateDescriptorSets(dev, &dsai, &ds)) { printf("RT_PROBE FAIL descriptor set\n"); return 2; }
    VkWriteDescriptorSetAccelerationStructureKHR was = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR, NULL, 1, &tlas };
    VkDescriptorBufferInfo dbi = { out.b, 0, VK_WHOLE_SIZE };
    VkWriteDescriptorSet wr[2] = { { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, &was, ds, 0, 0, 1, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, NULL, NULL, NULL },
                                   { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, NULL, ds, 1, 0, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, NULL, &dbi, NULL } };
    vkUpdateDescriptorSets(dev, 2, wr, 0, NULL);
    /* record: BLAS build, barrier, TLAS build, barrier, dispatch, barrier to host */
    VkCommandPoolCreateInfo cpci = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, 0, fam };
    VkCommandPool pool; vkCreateCommandPool(dev, &cpci, NULL, &pool);
    VkCommandBufferAllocateInfo cai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, pool, 0, 1 };
    VkCommandBuffer cmd; vkAllocateCommandBuffers(dev, &cai, &cmd);
    VkCommandBufferBeginInfo cbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, NULL };
    vkBeginCommandBuffer(cmd, &cbi);
    VkAccelerationStructureBuildRangeInfoKHR range = { 1, 0, 0, 0 }; const VkAccelerationStructureBuildRangeInfoKHR *pr = &range;
    vkCmdBuildAccelerationStructuresKHR(cmd, 1, &bg, &pr);
    VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR, VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR | VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR };
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, 0, 1, &mb, 0, NULL, 0, NULL);
    vkCmdBuildAccelerationStructuresKHR(cmd, 1, &tgi, &pr);
    mb.dstAccessMask = VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, pstage, 0, 1, &mb, 0, NULL, 0, NULL);
    vkCmdBindPipeline(cmd, bind, pipe);
    vkCmdBindDescriptorSets(cmd, bind, pl, 0, 1, &ds, 0, NULL);
    if (rtp) trace(cmd, &rg_r, &ms_r, &hit_r, &call_r, 16, 16, 1);
    else vkCmdDispatch(cmd, 1, 1, 1);
    VkMemoryBarrier hb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT };
    vkCmdPipelineBarrier(cmd, pstage, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &hb, 0, NULL, 0, NULL);
    vkEndCommandBuffer(cmd);
    submit_wait(dev, q, cmd, rtp ? "blas+tlas+trace-rays" : "blas+tlas+ray-query");
    const uint32_t *o = out.map; int hits = 0, misses = 0, wrong = 0, edge = 0; double maxdt = 0;
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) {
        int i = y * 16 + x; double px = (x + 0.5) * 0.125 - 1, py = (y + 0.5) * 0.125 - 1;
        int exp = inside(px, py); float t; memcpy(&t, &o[2 * i + 1], 4);
        if (exp < 0) { edge++; continue; }
        if (exp == 1 && o[2 * i] == 1 && fabs(t - 1.0) < 1e-5) { hits++; maxdt = fmax(maxdt, fabs(t - 1.0)); }
        else if (exp == 0 && o[2 * i] == 0 && o[2 * i + 1] == 0) misses++;
        else { if (wrong < 8) printf("  ray %d (%.4f,%.4f): expected %s, got flag=%u t=%g\n", i, px, py, exp ? "hit" : "miss", o[2 * i], t); wrong++; }
    }
    printf("RAYS hits=%d misses=%d wrong=%d edge_unchecked=%d max|t-1|=%.2g\n", hits, misses, wrong, edge, maxdt);
    vkDestroyCommandPool(dev, pool, NULL); vkDestroyPipeline(dev, pipe, NULL); vkDestroyDescriptorPool(dev, dp, NULL);
    vkDestroyPipelineLayout(dev, pl, NULL); vkDestroyDescriptorSetLayout(dev, dsl, NULL);
    for (int k = 0; k < 3; k++) if (sm[k]) vkDestroyShaderModule(dev, sm[k], NULL);
    if (rtp) free_buf(dev, &sbt);
    vkDestroyAccelerationStructureKHR(dev, tlas, NULL); vkDestroyAccelerationStructureKHR(dev, blas, NULL);
    free_buf(dev, &out); free_buf(dev, &scratch); free_buf(dev, &tlas_mem); free_buf(dev, &blas_mem); free_buf(dev, &ib); free_buf(dev, &vb);
    vkDestroyDevice(dev, NULL);
    int pass = wrong == 0 && hits > 0 && misses > 0;
    printf("RT_PROBE %s %s\n", tag, pass ? "PASS" : "FAIL");
    return pass ? 0 : 1;
}

/* ---------------- P5: VK_NVX_binary_import (the path NGX/DLSS uses) ---------------- */
static const char k_ptx[] =
    ".version 7.0\n.target sm_70\n.address_size 64\n"
    ".visible .entry nvg_store(.param .u64 out, .param .u32 base)\n{\n"
    "  .reg .b32 %r<6>;\n  .reg .b64 %rd<5>;\n"
    "  ld.param.u64 %rd1, [out];\n  ld.param.u32 %r1, [base];\n"
    "  mov.u32 %r2, %tid.x;\n  mov.u32 %r3, %ctaid.x;\n  mov.u32 %r4, %ntid.x;\n"
    "  mad.lo.u32 %r5, %r3, %r4, %r2;\n"
    "  cvta.to.global.u64 %rd2, %rd1;\n  mul.wide.u32 %rd3, %r5, 4;\n  add.u64 %rd4, %rd2, %rd3;\n"
    "  xor.b32 %r5, %r5, %r1;\n  st.global.u32 [%rd4], %r5;\n  ret;\n}\n";
static int binary_import(void) {
    VkPhysicalDeviceVulkan12Features v12 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
    v12.bufferDeviceAddress = VK_TRUE;
    VkPhysicalDeviceFeatures2 f2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &v12 };
    const char *exts[] = { "VK_NVX_binary_import", "VK_NVX_image_view_handle" };
    VkDevice dev; VkResult r;
    show_optional("before_nvx_device");
    int ok = create_device(exts, 2, &f2, &dev, &r);
    show_optional("after_nvx_device");
    if (!ok) { printf("RT_PROBE NVX_REFUSED vkCreateDevice %d\n", r); return 4; }
    gdpa = (PFN_vkGetDeviceProcAddr)gipa(inst, "vkGetDeviceProcAddr");
    D(vkGetDeviceQueue) D(vkCreateCommandPool) D(vkAllocateCommandBuffers) D(vkBeginCommandBuffer) D(vkEndCommandBuffer)
    D(vkCmdPipelineBarrier) D(vkCreateCuModuleNVX) D(vkCreateCuFunctionNVX) D(vkCmdCuLaunchKernelNVX) D(vkDestroyCuFunctionNVX)
    D(vkDestroyCuModuleNVX) D(vkDestroyCommandPool) D(vkDestroyDevice)
    VkQueue q; vkGetDeviceQueue(dev, fam, 0, &q);
    struct buf out;
    if (make_buf(dev, &out, 4096, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, 1) || !out.addr) { printf("RT_PROBE FAIL NVX buffer\n"); return 2; }
    memset(out.map, 0, 4096);
    /* NVG_PROBE_CUBIN=file: a prebuilt sm_120 cubin instead of PTX (no JIT; the form NGX ships). Its entry is
     * k(int *p) { p[threadIdx.x] = threadIdx.x; }, launched as one block of 256 threads. */
    const char *cubin_path = getenv("NVG_PROBE_CUBIN");
    static unsigned char cubin[1 << 20]; size_t cubin_len = 0;
    if (cubin_path) {
        FILE *cf = fopen(cubin_path, "rb");
        if (!cf || !(cubin_len = fread(cubin, 1, sizeof cubin, cf)) || !feof(cf)) { printf("RT_PROBE FAIL cubin %s\n", cubin_path); if (cf) fclose(cf); return 2; }
        fclose(cf);
    }
    const char *kind = cubin_path ? "cubin" : "PTX";
    VkCuModuleCreateInfoNVX mci = { VK_STRUCTURE_TYPE_CU_MODULE_CREATE_INFO_NVX, NULL, cubin_path ? cubin_len : sizeof k_ptx, cubin_path ? (const void *)cubin : (const void *)k_ptx };
    VkCuModuleNVX mod; double t0 = now_ms();
    if ((r = vkCreateCuModuleNVX(dev, &mci, NULL, &mod))) { printf("RT_PROBE NVX_MODULE_REFUSED %d (%s through vkCreateCuModuleNVX)\n", r, kind); vkDestroyDevice(dev, NULL); return 4; }
    VkCuFunctionCreateInfoNVX fci = { VK_STRUCTURE_TYPE_CU_FUNCTION_CREATE_INFO_NVX, NULL, mod, cubin_path ? "k" : "nvg_store" };
    VkCuFunctionNVX fn;
    if ((r = vkCreateCuFunctionNVX(dev, &fci, NULL, &fn))) { printf("RT_PROBE NVX_FUNCTION_REFUSED %d\n", r); return 4; }
    printf("%s module+function in %.1f ms\n", kind, now_ms() - t0);
    VkCommandPoolCreateInfo cpci = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, 0, fam };
    VkCommandPool pool; vkCreateCommandPool(dev, &cpci, NULL, &pool);
    VkCommandBufferAllocateInfo cai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, pool, 0, 1 };
    VkCommandBuffer cmd; vkAllocateCommandBuffers(dev, &cai, &cmd);
    VkCommandBufferBeginInfo cbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, NULL };
    vkBeginCommandBuffer(cmd, &cbi);
    uint64_t a = out.addr; uint32_t base = 0x5a5a0000u; const void *params[2] = { &a, &base };
    VkCuLaunchInfoNVX li = { VK_STRUCTURE_TYPE_CU_LAUNCH_INFO_NVX, NULL, fn, cubin_path ? 1 : 4, 1, 1, 256, 1, 1, 0, cubin_path ? 1 : 2, params, 0, NULL };
    vkCmdCuLaunchKernelNVX(cmd, &li);
    VkMemoryBarrier hb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT };
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &hb, 0, NULL, 0, NULL);
    vkEndCommandBuffer(cmd);
    submit_wait(dev, q, cmd, cubin_path ? "nvx-cubin-kernel" : "nvx-ptx-kernel");
    int repeat = getenv("NVG_NVX_REPEAT") ? atoi(getenv("NVG_NVX_REPEAT")) : 0; if (repeat < 0 || repeat > 1000) repeat = 0;
    if (repeat) {   /* the same launch again (same base: the words checked below stay valid); one-time buffers re-recorded */
        PFN_vkResetCommandPool rcp = (PFN_vkResetCommandPool)gdpa(dev, "vkResetCommandPool");
        for (int i = 0; i < repeat; i++) {
            char label[48]; snprintf(label, sizeof label, "nvx-%s-repeat #%d", cubin_path ? "cubin" : "ptx", i);
            rcp(dev, pool, 0);
            vkBeginCommandBuffer(cmd, &cbi);
            vkCmdCuLaunchKernelNVX(cmd, &li);
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &hb, 0, NULL, 0, NULL);
            vkEndCommandBuffer(cmd);
            submit_wait(dev, q, cmd, label);
        }
    }
    const uint32_t *o = out.map; int good = 0, want = cubin_path ? 256 : 1024;
    for (uint32_t i = 0; i < (uint32_t)want; i++) good += o[i] == (cubin_path ? i : (i ^ base));
    if (cubin_path) for (uint32_t i = 256; i < 1024; i++) good -= o[i] != 0;   /* nothing past the block */
    printf("NVX %s words %d/%d (first %08x %08x)\n", kind, good, want, o[0], o[1]);
    vkDestroyCommandPool(dev, pool, NULL); vkDestroyCuFunctionNVX(dev, fn, NULL); vkDestroyCuModuleNVX(dev, mod, NULL);
    free_buf(dev, &out); vkDestroyDevice(dev, NULL);
    printf("RT_PROBE NVX_KERNEL %s %s\n", kind, good == want ? "PASS" : "FAIL");
    return good == want ? 0 : 1;
}

/* ---------------- P7: NVML through the guest's own dlopen (what NGX core does) ---------------- */
static void *(*g_dlopen)(const char *); static void *(*g_dlsym)(void *, const char *); static const char *(*g_dlerror)(void);

/* ---------------- Pc: CUDA driver API submit -> fence (2508c38b:docs/historico/fence-latency.md) ---------------- */
static int cmp_double(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }
static double pct(const double *sorted, int n, double p) { int i = (int)(p * n); return sorted[i >= n ? n - 1 : i]; }
struct res { int fds, sockets, threads; long long rm_live; double rss_mb; };   /* what a RES mark counts: see res_mark */
static struct res res_mark(const char *label);
static void res_mark_fwd(const char *label);
static int cuda_latency(void) {
    if (!g_dlopen || !g_dlsym) { printf("RT_PROBE FAIL facade without guest dlopen (Stage 149 build?)\n"); return 2; }
    void *h = g_dlopen("libcuda.so.1");
    show_optional("after_cuda_dlopen");
    if (!h) { printf("RT_PROBE CUDA_REFUSED dlopen %s\n", g_dlerror ? g_dlerror() : "?"); return 4; }
    typedef int (*f_u)(unsigned); typedef int (*f_dg)(int *, int); typedef int (*f_pr)(void **, int); typedef int (*f_d)(int);
    typedef int (*f_sf)(int, unsigned); typedef int (*f_p)(void *); typedef int (*f_ml)(void **, const void *);
    typedef int (*f_mf)(void **, void *, const char *); typedef int (*f_ma)(unsigned long long *, size_t); typedef int (*f_ull)(unsigned long long);
    typedef int (*f_ec)(void **, unsigned); typedef int (*f_er)(void *, void *); typedef int (*f_et)(float *, void *, void *);
    typedef int (*f_cp)(void *, unsigned long long, size_t); typedef int (*f_en)(int, const char **);
    typedef int (*f_lk)(void *, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, void *, void **, void **);
#define G(T, n) T n = (T)g_dlsym(h, #n); if (!n) { printf("RT_PROBE CUDA_FAIL missing %s\n", #n); return 2; }
    G(f_u, cuInit) G(f_dg, cuDeviceGet) G(f_sf, cuDevicePrimaryCtxSetFlags_v2) G(f_pr, cuDevicePrimaryCtxRetain)
    G(f_d, cuDevicePrimaryCtxRelease_v2) G(f_p, cuCtxSetCurrent) G(f_ml, cuModuleLoadData) G(f_mf, cuModuleGetFunction)
    G(f_ma, cuMemAlloc_v2) G(f_ull, cuMemFree_v2) G(f_p, cuModuleUnload) G(f_ec, cuEventCreate) G(f_er, cuEventRecord)
    G(f_p, cuEventDestroy_v2) G(f_et, cuEventElapsedTime) G(f_p, cuStreamSynchronize) G(f_cp, cuMemcpyDtoH_v2)
    G(f_lk, cuLaunchKernel) G(f_en, cuGetErrorName)
#undef G
#define CU(call) do { int e_ = (call); if (e_) { const char *n_ = "?"; cuGetErrorName(e_, &n_); \
        printf("RT_PROBE CUDA_REFUSED %s = %d (%s)\n", #call, e_, n_); fflush(stdout); return 4; } } while (0)
    int reps = getenv("NVG_CUDA_REPEAT") ? atoi(getenv("NVG_CUDA_REPEAT")) : 64; if (reps < 1 || reps > 1000) reps = 64;
    double t0 = now_ms();
    CU(cuInit(0));
    printf("cuInit(0) in %.1f ms\n", now_ms() - t0);
    show_optional("after_cuInit");
    res_mark_fwd("after_cuInit");   /* libcuda keeps its RM descriptors until the process exits (no cuDeinit): the baseline */
    int dev = -1; CU(cuDeviceGet(&dev, 0));
    static const struct { unsigned flags; const char *name; } modes[2] = { { 0, "auto" }, { 4, "blocking" } };
    static double cpu[1000], gpu[1000];
    int worst = 0;
    for (int m = 0; m < 2; m++) {
        void *ctx = NULL, *mod = NULL, *fn = NULL, *e0 = NULL, *e1 = NULL; unsigned long long d = 0;
        CU(cuDevicePrimaryCtxSetFlags_v2(dev, modes[m].flags));
        CU(cuDevicePrimaryCtxRetain(&ctx, dev)); CU(cuCtxSetCurrent(ctx));
        t0 = now_ms();
        /* NVG_CUDA_CUBIN=1: the sm_120 cubin (no JIT, the RTX 50's own SASS) instead of the PTX; same kernel and check. */
        const int cubin = getenv("NVG_CUDA_CUBIN") && !strcmp(getenv("NVG_CUDA_CUBIN"), "1");
        CU(cuModuleLoadData(&mod, cubin ? (const void *)k_sm120_cubin : (const void *)k_ptx)); CU(cuModuleGetFunction(&fn, mod, "nvg_store"));
        printf("cuda-%s module+function (%s) in %.1f ms\n", modes[m].name, cubin ? "cubin sm_120" : "ptx", now_ms() - t0);
        CU(cuMemAlloc_v2(&d, 4096)); CU(cuEventCreate(&e0, 0)); CU(cuEventCreate(&e1, 0));
        uint32_t base = 0;
        for (int i = 0; i < reps; i++) {
            base = 0x5a5a0000u + (uint32_t)i; void *params[2] = { &d, &base }; float g = -1;
            t0 = now_ms();
            CU(cuEventRecord(e0, NULL)); CU(cuLaunchKernel(fn, 4, 1, 1, 256, 1, 1, 0, NULL, params, NULL)); CU(cuEventRecord(e1, NULL));
            CU(cuStreamSynchronize(NULL));
            cpu[i] = now_ms() - t0;
            CU(cuEventElapsedTime(&g, e0, e1)); gpu[i] = g;
            printf("cuda-%s #%d: submit -> fence %.3f ms gpu %.3f ms\n", modes[m].name, i, cpu[i], gpu[i]);
        }
        static uint32_t words[1024]; int good = 0;
        CU(cuMemcpyDtoH_v2(words, d, sizeof words));
        for (uint32_t i = 0; i < 1024; i++) good += words[i] == (i ^ base);
        CU(cuEventDestroy_v2(e0)); CU(cuEventDestroy_v2(e1)); CU(cuMemFree_v2(d)); CU(cuModuleUnload(mod));
        CU(cuCtxSetCurrent(NULL)); CU(cuDevicePrimaryCtxRelease_v2(dev));
        int slow = 0; for (int i = 0; i < reps; i++) slow += cpu[i] >= 5.0;
        qsort(cpu, (size_t)reps, sizeof *cpu, cmp_double); qsort(gpu, (size_t)reps, sizeof *gpu, cmp_double);
        printf("RT_PROBE CUDA_LATENCY %s %s words %d/1024 n=%d cpu_ms p50 %.3f p99 %.3f max %.3f ge5ms %d gpu_ms p50 %.3f p99 %.3f\n",
               modes[m].name, good == 1024 ? "PASS" : "FAIL", good, reps, pct(cpu, reps, .5), pct(cpu, reps, .99), cpu[reps - 1], slow,
               pct(gpu, reps, .5), pct(gpu, reps, .99));
        fflush(stdout);
        if (good != 1024) worst = 1;
    }
#undef CU
    show_optional("after_cuda_latency");
    res_mark_fwd("after_cuda");     /* both contexts released: back to the after_cuInit count, or a leak */
    return worst;
}

#include "rt_probe_cuda_mem.h"
#include "rt_probe_cuda_api.h"
#include "rt_probe_cuda_vk.h"
#include "rt_probe_optix.h"
#include "rt_probe_cuda_img.h"

static unsigned ngx_arch(unsigned a, unsigned chip) {   /* libnvidia-ngx nvmlArchToNGX, per the cloud's disassembly */
    switch (a) { case 5: return 0x140; case 6: return 0x160; case 7: return 0x170; case 8: return 0x190; case 9: return 0x180;
    case 10: if (chip <= 0x53) return chip < 0x51 ? 0x1a0 : 0x1b0; return chip - 0x5e < 2 ? 0x1a0 : 0x1b0;
    default: return a > 6 ? 0x7ffffff : 0; }
}
static int nvml_check(void) {
    if (!g_dlopen || !g_dlsym) { printf("RT_PROBE FAIL facade without guest dlopen (Stage 149 build?)\n"); return 2; }
    double t0 = now_ms();
    void *h = g_dlopen("libnvidia-ml.so.1");
    show_optional("after_nvml_dlopen");
    if (!h) { printf("RT_PROBE NVML_REFUSED dlopen %s\n", g_dlerror ? g_dlerror() : "?"); return 4; }
    printf("nvml dlopen in %.1f ms\n", now_ms() - t0);
    typedef int (*f_u)(unsigned); typedef int (*f_v)(void); typedef int (*f_pu)(unsigned *); typedef int (*f_h)(unsigned, void **);
    typedef int (*f_da)(void *, unsigned *); typedef int (*f_et)(void **, const unsigned char *); typedef const char *(*f_es)(int);
#define G(T, n) T n = (T)g_dlsym(h, #n); if (!n) { printf("RT_PROBE NVML_FAIL missing %s\n", #n); return 2; }
    G(f_u, nvmlInitWithFlags) G(f_v, nvmlShutdown) G(f_pu, nvmlDeviceGetCount_v2) G(f_h, nvmlDeviceGetHandleByIndex_v2)
    G(f_da, nvmlDeviceGetArchitecture) G(f_et, nvmlInternalGetExportTable) G(f_es, nvmlErrorString)
#undef G
    int (*uuidf)(void *, char *, unsigned) = (int (*)(void *, char *, unsigned))g_dlsym(h, "nvmlDeviceGetUUID");
    /* read-only P-state and graphics clock (2508c38b:docs/historico/cuda-perf-boost.md): shows whether a CUDA boost outlived its process.
     * Optional: a refused or missing query is printed with its error and never changes the NVML verdict. */
    int (*pstatef)(void *, int *) = (int (*)(void *, int *))g_dlsym(h, "nvmlDeviceGetPerformanceState");
    int (*clockf)(void *, int, unsigned *) = (int (*)(void *, int, unsigned *))g_dlsym(h, "nvmlDeviceGetClockInfo");
    static const unsigned char etbl_id[16] = { 0xc4,0xfe,0x3e,0x6c,0xc9,0x8f,0x6c,0x4e,0xa3,0x27,0xee,0x69,0x6e,0x12,0xf7,0xc4 };
    t0 = now_ms();
    int r = nvmlInitWithFlags(0);
    printf("nvmlInitWithFlags(0) = %d (%s) in %.1f ms\n", r, nvmlErrorString(r), now_ms() - t0); fflush(stdout);
    if (r) { printf("RT_PROBE NVML_INIT_REFUSED %d\n", r); return 4; }
    void *etbl = NULL; r = nvmlInternalGetExportTable(&etbl, etbl_id);
    printf("nvmlInternalGetExportTable(6c3efec4-...) = %d size=0x%llx\n", r, etbl ? (unsigned long long)*(uint64_t *)etbl : 0ull);
    f_da chiparch = (!r && etbl && *(uint64_t *)etbl > 0x808) ? *(f_da *)((char *)etbl + 0x808) : NULL;
    unsigned n = 0; r = nvmlDeviceGetCount_v2(&n);
    printf("nvmlDeviceGetCount_v2 = %d (%s) n=%u\n", r, nvmlErrorString(r), n);
    unsigned best = 0;
    for (unsigned i = 0; !r && i < n; i++) {
        void *d = NULL; unsigned a = 0, chip = 0xffffffffu;
        int q = nvmlDeviceGetHandleByIndex_v2(i, &d);
        if (!q) q = nvmlDeviceGetArchitecture(d, &a);
        if (!q && chiparch) q = chiparch(d, &chip);
        char uuid[96] = ""; int qu = uuidf ? uuidf(d, uuid, sizeof uuid) : -1;   /* the DLSS snippet's own path */
        printf("NVML device %u: rc=%d (%s) arch=%u chip=0x%x ngx_arch=0x%x uuid_rc=%d uuid=%s\n", i, q, nvmlErrorString(q), a, chip, q ? 0 : ngx_arch(a, chip), qu, qu ? "" : uuid);
        if (!q) {
            int ps = -1; unsigned gr = 0, mem = 0;
            int qp = pstatef ? pstatef(d, &ps) : -1, qg = clockf ? clockf(d, 0, &gr) : -1, qm = clockf ? clockf(d, 2, &mem) : -1;   /* NVML_CLOCK_GRAPHICS, NVML_CLOCK_MEM */
            printf("NVML_PSTATE device %u: pstate_rc=%d pstate=P%d graphics_rc=%d graphics_mhz=%u mem_rc=%d mem_mhz=%u\n", i, qp, ps, qg, gr, qm, mem);
        }
        if (!q && a >= 6 && ngx_arch(a, chip) > best) best = ngx_arch(a, chip);
    }
    show_optional("nvml_initialised");
    int s2 = nvmlShutdown();
    printf("nvmlShutdown = %d\n", s2);
    printf("RT_PROBE NVML %s ngx_arch=0x%x\n", best == 0x1b0 && chiparch ? "PASS" : "FAIL", best);
    return best == 0x1b0 && chiparch && !s2 ? 0 : 1;
}

/* ---------------- P7: NGX core Init and DLSS SR capabilities through the guest NGX probe ---------------- */
/* libnvg_ngx_probe.so (native/ngx, DLSS SDK 310.9.16's libnvsdk_ngx.a) is a guest ELF module: it is dlopen()ed in the
 * guest namespace like any vendor module, and it reaches libnvidia-ngx.so.1, NVML and the DLSS snippet by itself. */
/* Stage 149: DLSS SR on the RTX 5050 through the probe (DLSS SDK 310.9.16): CreateFeature 960x540 -> 1920x1080, then
 * EvaluateFeature on inputs cleared to known values (colour (0.25,0.5,0.75,1), motion 0, depth 0.5, InReset=1) and a
 * read-back of the whole output. PASS only if every output pixel was written and the centre reproduces the flat input
 * colour within 0.02. Times are submit -> fence of this one-shot command buffer, never a frame rate. */
static int dlss_sr_run(void *h, VkDevice dev, PFN_vkGetDeviceProcAddr ngdpa) {
#define G(T, n) T n = (T)g_dlsym(h, #n); if (!n) { printf("RT_PROBE NGX_FAIL missing %s\n", #n); return 2; }
    typedef int (*f_cmd)(VkCommandBuffer); typedef int (*f_res)(float *, unsigned *); typedef int (*f_v)(void);
    G(f_cmd, nvg_ngx_probe_dlss_create) G(f_cmd, nvg_ngx_probe_dlss_eval) G(f_res, nvg_ngx_probe_dlss_eval_result) G(f_v, nvg_ngx_probe_dlss_release)
#undef G
    PFN_vkGetDeviceProcAddr saved = gdpa; gdpa = ngdpa;
    D(vkGetDeviceQueue) D(vkCreateCommandPool) D(vkAllocateCommandBuffers) D(vkBeginCommandBuffer) D(vkEndCommandBuffer)
    D(vkResetCommandPool) D(vkDestroyCommandPool)
    VkQueue q; vkGetDeviceQueue(dev, fam, 0, &q);
    VkCommandPoolCreateInfo cpci = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, 0, fam };
    VkCommandPool pool; if (vkCreateCommandPool(dev, &cpci, NULL, &pool)) { gdpa = saved; printf("RT_PROBE NGX_FAIL command pool\n"); return 2; }
    VkCommandBufferAllocateInfo cai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, pool, 0, 1 };
    VkCommandBufferBeginInfo cbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, NULL };
    VkCommandBuffer cmd; int rc = 0;
    vkAllocateCommandBuffers(dev, &cai, &cmd); vkBeginCommandBuffer(cmd, &cbi);
    double t0 = now_ms();
    int cr = nvg_ngx_probe_dlss_create(cmd);
    printf("DLSS SR CreateFeature 960x540->1920x1080 MaxPerf -> 0x%x (record %.1f ms)\n", cr, now_ms() - t0); fflush(stdout);
    vkEndCommandBuffer(cmd);
    if (cr != 1) { printf("RT_PROBE DLSS_SR_CREATE FAIL 0x%x\n", cr); rc = 1; goto out; }
    submit_wait(dev, q, cmd, "DLSS SR create");
    printf("RT_PROBE DLSS_SR_CREATE PASS\n");
    float c[4] = { 0 }; unsigned nz = 0;
    for (int it = 0; it < 3; it++) {
        vkResetCommandPool(dev, pool, 0);
        vkAllocateCommandBuffers(dev, &cai, &cmd); vkBeginCommandBuffer(cmd, &cbi);
        t0 = now_ms();
        int er = nvg_ngx_probe_dlss_eval(cmd);
        printf("DLSS SR EvaluateFeature #%d -> 0x%x (record %.1f ms)\n", it, er, now_ms() - t0); fflush(stdout);
        vkEndCommandBuffer(cmd);
        if (er != 1) { printf("RT_PROBE DLSS_SR_EVAL FAIL 0x%x\n", er); rc = 1; goto out; }
        submit_wait(dev, q, cmd, "DLSS SR clear+eval+readback copy");
        if (nvg_ngx_probe_dlss_eval_result(c, &nz)) { printf("RT_PROBE DLSS_SR_EVAL FAIL readback\n"); rc = 1; goto out; }
        printf("DLSS SR output #%d: %u/%u pixels written, centre=(%.4f,%.4f,%.4f,%.4f) input=(0.25,0.5,0.75,1)\n", it, nz, 1920u * 1080u, c[0], c[1], c[2], c[3]);
    }
    int good = nz == 1920u * 1080u && fabsf(c[0] - 0.25f) < 0.02f && fabsf(c[1] - 0.5f) < 0.02f && fabsf(c[2] - 0.75f) < 0.02f;
    printf("RT_PROBE DLSS_SR_EVAL %s\n", good ? "PASS" : "MISMATCH");
    if (!good) rc = 1;
out:
    { int rr = nvg_ngx_probe_dlss_release(); printf("NVSDK_NGX_VULKAN_ReleaseFeature -> 0x%x\n", rr); }
    vkDestroyCommandPool(dev, pool, NULL);
    gdpa = saved;
    return rc;
}

/* Stage 149: NGX probe v2 sequence (2508c38b:docs/historico/diseno/ngx-analisis-v2.md section 5): DLSS SR on a gradient+checker pattern
 * against a CPU bilinear reference, DLAA (in == out), the other quality modes, Ray Reconstruction (DLSS-D) and Frame
 * Generation / Multi Frame Generation (DLSS-G) against a shifted-pattern reference. Thresholds are provisional; every
 * number is printed. gpu_ms is the GPU time of one EvaluateFeature (timestamps), never a frame rate, and generated
 * frames are never counted as rendered frames. */
typedef struct { uint32_t width, height, compared_pixels, written_pixels, nonfinite_pixels; float mean_abs_err, max_abs_err;
                 uint32_t max_err_x, max_err_y; float mean_abs_err_rgb[3], out_mean[3], ref_mean[3];
                 uint32_t sample_x[5], sample_y[5]; float sample_out[5][4], sample_ref[5][4]; float gpu_ms, ref_shift_px; } ngx_stats;
static int ngx_stats_ok(const char *what, const ngx_stats *st, float mae_max) {
    printf("%s: %ux%u written=%u compared=%u nonfinite=%u mae=%.4f (rgb %.4f %.4f %.4f) max=%.4f@(%u,%u) out_mean=(%.4f,%.4f,%.4f) ref_mean=(%.4f,%.4f,%.4f) gpu_ms=%.3f shift=%.1f centre out=(%.4f,%.4f,%.4f) ref=(%.4f,%.4f,%.4f)\n",
           what, st->width, st->height, st->written_pixels, st->compared_pixels, st->nonfinite_pixels, st->mean_abs_err,
           st->mean_abs_err_rgb[0], st->mean_abs_err_rgb[1], st->mean_abs_err_rgb[2], st->max_abs_err, st->max_err_x, st->max_err_y,
           st->out_mean[0], st->out_mean[1], st->out_mean[2], st->ref_mean[0], st->ref_mean[1], st->ref_mean[2], st->gpu_ms, st->ref_shift_px,
           st->sample_out[0][0], st->sample_out[0][1], st->sample_out[0][2], st->sample_ref[0][0], st->sample_ref[0][1], st->sample_ref[0][2]);
    int ok = st->nonfinite_pixels == 0 && st->written_pixels == st->width * st->height && st->mean_abs_err <= mae_max;
    for (int c = 0; c < 3; c++) if (fabsf(st->out_mean[c] - st->ref_mean[c]) > 0.02f) ok = 0;
    return ok;
}
/* NVG_NGX_SUSTAIN=N (1..1000): after each feature's checked evaluations, N more back to back with the same inputs and
 * no CPU comparison between them, then one comparison of the last output. The checked sequence reads back and
 * compares 2 MPix on the CPU after every evaluation, so the GPU idles most of the time and its DVFS settles at a low
 * P-state once the ICD's 2 s boost ends (K1 boot 12, k1perf: RR in P5 at ~800 MHz, a sustained load stays in P0).
 * These evaluations keep the GPU busy, so their submit -> fence times are comparable with a game's. Labels carry
 * "sustain"; tools/cuinit/fence_latency.py groups them apart. */
static int ngx_sustain_count(void) {
    const char *e = getenv("NVG_NGX_SUSTAIN");
    int n = e ? atoi(e) : 0;
    return n >= 1 && n <= 1000 ? n : 0;
}
/* NVG_NGX_REUSE=1 with NVG_NGX_SUSTAIN: the sustained evaluations reuse the previous one's images, memory and inputs
 * (nvg_ngx_probe_set_reuse) and record only the evaluation and the readback. Without it every evaluation frees and
 * creates all its resources and builds its inputs on the CPU: K1 boot 12 (k1sus2), ~72-87 ms per evaluation for 10-18
 * ms of GPU, the GSP saw the GPU ~25 % busy and its DVFS stayed in P5. The SUSTAIN line gives the wall time per
 * evaluation either way. */
static int ngx_reuse_wanted(void) {
    const char *e = getenv("NVG_NGX_REUSE");
    return e && !strcmp(e, "1");
}
static int ngx_v2_run(void *h, VkDevice dev, PFN_vkGetDeviceProcAddr ngdpa) {
#define G(T, n) T n = (T)g_dlsym(h, #n); if (!n) { printf("RT_PROBE NGX_FAIL missing %s\n", #n); return 2; }
    typedef int (*f_v)(void); typedef int (*f_u)(uint32_t);
    typedef int (*f_create2)(VkCommandBuffer, unsigned, unsigned, unsigned, unsigned, int, int);
    typedef int (*f_eval2)(VkCommandBuffer, unsigned, int); typedef int (*f_stats)(ngx_stats *);
    typedef int (*f_opt)(unsigned, unsigned, int, unsigned *, unsigned *, unsigned *, unsigned *, unsigned *, unsigned *);
    typedef int (*f_rrcaps)(int *, int *, unsigned *, int *); typedef int (*f_fgcaps)(int *, int *, unsigned *, int *, unsigned *);
    typedef int (*f_fgcreate)(VkCommandBuffer, unsigned, unsigned, VkFormat); typedef int (*f_fgeval)(VkCommandBuffer, int, int, unsigned, unsigned, int);
    G(f_v, nvg_ngx_probe_api_version) G(f_u, nvg_ngx_probe_set_queue_family) G(f_opt, nvg_ngx_probe_dlss_optimal)
    G(f_create2, nvg_ngx_probe_dlss_create2) G(f_eval2, nvg_ngx_probe_dlss_eval2) G(f_stats, nvg_ngx_probe_dlss_stats) G(f_v, nvg_ngx_probe_dlss_release)
    G(f_rrcaps, nvg_ngx_probe_rr_caps) G(f_create2, nvg_ngx_probe_rr_create) G(f_eval2, nvg_ngx_probe_rr_eval) G(f_stats, nvg_ngx_probe_rr_stats) G(f_v, nvg_ngx_probe_rr_release)
    G(f_fgcaps, nvg_ngx_probe_fg_caps) G(f_fgcreate, nvg_ngx_probe_fg_create) G(f_fgeval, nvg_ngx_probe_fg_eval) G(f_stats, nvg_ngx_probe_fg_stats) G(f_v, nvg_ngx_probe_fg_release)
#undef G
    printf("NGX probe api_version=%d\n", nvg_ngx_probe_api_version());
    nvg_ngx_probe_set_queue_family(fam);
    PFN_vkGetDeviceProcAddr saved = gdpa; gdpa = ngdpa;
    D(vkGetDeviceQueue) D(vkCreateCommandPool) D(vkAllocateCommandBuffers) D(vkBeginCommandBuffer) D(vkEndCommandBuffer)
    D(vkResetCommandPool) D(vkDestroyCommandPool)
    VkQueue q; vkGetDeviceQueue(dev, fam, 0, &q);
    VkCommandPoolCreateInfo cpci = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, 0, fam };
    VkCommandPool pool; if (vkCreateCommandPool(dev, &cpci, NULL, &pool)) { gdpa = saved; printf("RT_PROBE NGX_FAIL command pool\n"); return 2; }
    VkCommandBufferAllocateInfo cai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, pool, 0, 1 };
    VkCommandBufferBeginInfo cbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, NULL };
    VkCommandBuffer cmd; int rc = 0, r; ngx_stats st;
    const int sustain = ngx_sustain_count();
    /* optional: a probe library from before set_reuse runs the sustained evaluations without reuse */
    int (*set_reuse)(int) = (int (*)(int))g_dlsym(h, "nvg_ngx_probe_set_reuse");
    const int reuse = sustain && ngx_reuse_wanted() && set_reuse;
    if (sustain && ngx_reuse_wanted() && !set_reuse) printf("RT_PROBE NGX_REUSE unavailable (probe library without set_reuse)\n");
    double sus_t0 = 0;
#define SUSTAIN_BEGIN() do { if (reuse) set_reuse(1); sus_t0 = now_ms(); } while (0)
#define SUSTAIN_END(name, ok) do { double ms_ = now_ms() - sus_t0; if (reuse) set_reuse(0); \
        printf("RT_PROBE %s %s n=%d reuse=%d wall_ms=%.1f per_eval_ms=%.2f\n", name, (ok) ? "PASS" : "MISMATCH", sustain, reuse, \
               ms_, ms_ / sustain); } while (0)
    /* one recorded call, submitted and waited; r is the call's NVSDK_NGX_Result */
#define RUN(label, call) do { vkResetCommandPool(dev, pool, 0); vkAllocateCommandBuffers(dev, &cai, &cmd); vkBeginCommandBuffer(cmd, &cbi); \
        r = (call); vkEndCommandBuffer(cmd); printf("%s -> 0x%x\n", label, r); fflush(stdout); if (r == 1) submit_wait(dev, q, cmd, label); fence_mark(label); } while (0)
    /* 1. DLSS SR Quality 960x540 -> 1920x1080 on the pattern */
    int sr_ok = 1;
    RUN("DLSS SR create2 960x540->1920x1080 Quality", nvg_ngx_probe_dlss_create2(cmd, 960, 540, 1920, 1080, 2, (1 << 1) | (1 << 6)));
    if (r != 1) sr_ok = 0;
    for (int i = 0; sr_ok && i < 4; i++) {
        char l[64]; snprintf(l, sizeof l, "DLSS SR eval2 pattern #%d", i);
        RUN(l, nvg_ngx_probe_dlss_eval2(cmd, 1, i == 0));
        if (r != 1 || nvg_ngx_probe_dlss_stats(&st)) { sr_ok = 0; break; }
        if (!ngx_stats_ok(l, &st, 0.05f) && i == 3) sr_ok = 0;
    }
    printf("RT_PROBE DLSS_SR_PATTERN %s\n", sr_ok ? "PASS" : "MISMATCH");
    if (sr_ok && sustain) {
        int ok = 1;
        SUSTAIN_BEGIN();
        for (int i = 0; ok && i < sustain; i++) {
            char l[64]; snprintf(l, sizeof l, "DLSS SR eval2 sustain #%d", i);
            RUN(l, nvg_ngx_probe_dlss_eval2(cmd, 1, 0));
            if (r != 1) ok = 0;
        }
        double ms_sr = now_ms() - sus_t0;
        if (ok && (nvg_ngx_probe_dlss_stats(&st) || !ngx_stats_ok("DLSS SR eval2 sustain last", &st, 0.05f))) ok = 0;
        sus_t0 = now_ms() - ms_sr;   /* the line's wall time leaves out the final comparison */
        SUSTAIN_END("DLSS_SR_SUSTAIN", ok);
    }
    nvg_ngx_probe_dlss_release();
    /* 2. DLAA 1920x1080 -> 1920x1080 */
    unsigned iw = 0, ih = 0, mnw = 0, mnh = 0, mxw = 0, mxh = 0;
    r = nvg_ngx_probe_dlss_optimal(1920, 1080, 5, &iw, &ih, &mnw, &mnh, &mxw, &mxh);
    printf("DLSS optimal DLAA 1920x1080 -> 0x%x in=%ux%u min=%ux%u max=%ux%u\n", r, iw, ih, mnw, mnh, mxw, mxh);
    int dlaa_ok = r == 1 && iw == 1920 && ih == 1080;
    if (dlaa_ok) {
        RUN("DLAA create2 1920x1080", nvg_ngx_probe_dlss_create2(cmd, 1920, 1080, 1920, 1080, 5, 1 << 6));
        if (r != 1) dlaa_ok = 0;
        for (int i = 0; dlaa_ok && i < 3; i++) {
            char l[64]; snprintf(l, sizeof l, "DLAA eval2 pattern #%d", i);
            RUN(l, nvg_ngx_probe_dlss_eval2(cmd, 1, i == 0));
            if (r != 1 || nvg_ngx_probe_dlss_stats(&st)) { dlaa_ok = 0; break; }
            if (!ngx_stats_ok(l, &st, 0.05f) && i == 2) dlaa_ok = 0;
        }
        nvg_ngx_probe_dlss_release();
    }
    printf("RT_PROBE DLAA %s\n", dlaa_ok ? "PASS" : "MISMATCH");
    /* 3. the other quality modes, input size from the snippet */
    static const struct { int pq; const char *name; } modes[] = { { 3, "UltraPerformance" }, { 0, "Performance" }, { 1, "Balanced" }, { 4, "UltraQuality" } };
    for (unsigned k = 0; k < 4; k++) {
        iw = ih = 0; r = nvg_ngx_probe_dlss_optimal(1920, 1080, modes[k].pq, &iw, &ih, NULL, NULL, NULL, NULL);
        printf("DLSS optimal %s -> 0x%x in=%ux%u\n", modes[k].name, r, iw, ih);
        if (r != 1 || !iw || !ih) { printf("RT_PROBE DLSS_MODE %s UNAVAILABLE\n", modes[k].name); continue; }
        int ok = 1; char l[96];
        snprintf(l, sizeof l, "DLSS %s create2 %ux%u->1920x1080", modes[k].name, iw, ih);
        RUN(l, nvg_ngx_probe_dlss_create2(cmd, iw, ih, 1920, 1080, modes[k].pq, (1 << 1) | (1 << 6)));
        if (r != 1) ok = 0;
        for (int i = 0; ok && i < 2; i++) {
            snprintf(l, sizeof l, "DLSS %s eval2 pattern #%d", modes[k].name, i);
            RUN(l, nvg_ngx_probe_dlss_eval2(cmd, 1, i == 0));
            if (r != 1 || nvg_ngx_probe_dlss_stats(&st)) { ok = 0; break; }
            if (!ngx_stats_ok(l, &st, 0.05f) && i == 1) ok = 0;
        }
        nvg_ngx_probe_dlss_release();
        printf("RT_PROBE DLSS_MODE %s %s\n", modes[k].name, ok ? "PASS" : "MISMATCH");
    }
    /* 3b. optimal settings of every mode at 1080p, 1440p and 4K (metal/docs/13 §6.1; Quality pq 2 included) */
    {
        static const unsigned outs[3][2] = { { 1920, 1080 }, { 2560, 1440 }, { 3840, 2160 } };
        for (unsigned o = 0; o < 3; o++)
            for (int pq = 0; pq <= 5; pq++) {
                iw = ih = mnw = mnh = mxw = mxh = 0;
                r = nvg_ngx_probe_dlss_optimal(outs[o][0], outs[o][1], pq, &iw, &ih, &mnw, &mnh, &mxw, &mxh);
                printf("RT_PROBE DLSS_OPTIMAL %ux%u pq%d -> 0x%x in=%ux%u min=%ux%u max=%ux%u\n", outs[o][0], outs[o][1], pq, r, iw, ih,
                       mnw, mnh, mxw, mxh);
            }
    }
    /* 3c. H1 and H2 (metal/docs/13 §5): a probe library of API 4 renders an analytic scene sampled with a known subpixel
     * offset. H1: 32 frames with Halton(2,3) offsets, DLSS told the offset with sign +1 and with sign -1, and a static run
     * with no jitter; the sign whose output is nearest the scene at output resolution is DLSS's convention. H2: the same
     * scene times 4 (HDR in RGBA16F), with and without IsHDR; MAE divided by 4 to compare. */
    typedef int (*f_jit)(VkCommandBuffer, float, float, float, float, float, int);
    f_jit ejit = (f_jit)g_dlsym(h, "nvg_ngx_probe_dlss_eval_jitter");
    if (!ejit) printf("RT_PROBE H1 UNAVAILABLE (probe library without dlss_eval_jitter: API < 4)\n");
    else {
        const int N = 32; float mae[5] = { -1, -1, -1, -1, -1 };
        /* runs: 0 sign +1, 1 sign -1, 2 static, 3 HDR sign best without IsHDR, 4 HDR sign best with IsHDR */
        static const char *const nm[5] = { "jitter+1", "jitter-1", "static", "hdr-noflag", "hdr-IsHDR" };
        int best = 0;
        for (int run = 0; run < 5; run++) {
            if (run == 3) best = mae[0] >= 0 && mae[1] >= 0 && mae[1] < mae[0] ? 1 : 0;
            const float sign = run == 1 || (run >= 3 && best == 1) ? -1.f : 1.f, scale = run >= 3 ? 4.f : 1.f;
            const int flags = (1 << 1) | (1 << 6) | (run == 4 ? 1 : 0);
            char l[96]; snprintf(l, sizeof l, "DLSS H %s create2 960x540->1920x1080 Quality", nm[run]);
            RUN(l, nvg_ngx_probe_dlss_create2(cmd, 960, 540, 1920, 1080, 2, flags));
            if (r != 1) { nvg_ngx_probe_dlss_release(); continue; }
            int ok = 1;
            for (int i = 0; ok && i < N; i++) {
                float dx = 0, dy = 0;
                if (run != 2) {   /* Halton(2,3) from index 1, centred */
                    float f = 1, x = 0, y = 0; unsigned k = (unsigned)i + 1;
                    for (unsigned t = k; t; t /= 2) { f /= 2; x += f * (float)(t % 2); }
                    f = 1; for (unsigned t = k; t; t /= 3) { f /= 3; y += f * (float)(t % 3); }
                    dx = x - 0.5f; dy = y - 0.5f;
                }
                snprintf(l, sizeof l, "DLSS H %s frame %d", nm[run], i);
                vkResetCommandPool(dev, pool, 0); vkAllocateCommandBuffers(dev, &cai, &cmd); vkBeginCommandBuffer(cmd, &cbi);
                r = ejit(cmd, dx, dy, sign * dx, sign * dy, scale, i == 0);
                vkEndCommandBuffer(cmd);
                if (r != 1) { printf("%s -> 0x%x\n", l, r); ok = 0; break; }
                submit_wait(dev, q, cmd, l);
            }
            fence_mark("DLSS H");
            if (ok && !nvg_ngx_probe_dlss_stats(&st)) {
                mae[run] = st.mean_abs_err / scale;
                printf("RT_PROBE H_RUN %s mae=%.5f (raw %.5f) nonfinite=%u\n", nm[run], mae[run], st.mean_abs_err, st.nonfinite_pixels);
            }
            nvg_ngx_probe_dlss_release();
        }
        if (mae[0] >= 0 && mae[1] >= 0) {
            const float lo = mae[0] < mae[1] ? mae[0] : mae[1], hi = mae[0] < mae[1] ? mae[1] : mae[0];
            printf("RT_PROBE H1 %s sign=%s mae_plus=%.5f mae_minus=%.5f mae_static=%.5f\n", lo < 0.8f * hi ? "PASS" : "UNDECIDED",
                   mae[0] < mae[1] ? "+1" : "-1", mae[0], mae[1], mae[2]);
        } else printf("RT_PROBE H1 FAIL (a run did not finish)\n");
        if (mae[3] >= 0 && mae[4] >= 0)
            printf("RT_PROBE H2 %s ishdr_better=%d mae_noflag=%.5f mae_ishdr=%.5f\n", mae[4] < 0.8f * mae[3] || mae[3] < 0.8f * mae[4] ? "PASS" : "UNDECIDED",
                   mae[4] < mae[3], mae[3], mae[4]);
        else printf("RT_PROBE H2 FAIL (a run did not finish)\n");
    }
    /* 4. Ray Reconstruction */
    int ra = -1, ru = -1, rinit = 0; unsigned rmin = 0;
    r = nvg_ngx_probe_rr_caps(&ra, &ru, &rmin, &rinit);
    printf("DLSS RR caps -> 0x%x available=%d needs_update=%d min_driver=%u.%u init_result=0x%x\n", r, ra, ru, rmin >> 16, rmin & 0xffff, (unsigned)rinit);
    int rr_ok = r == 1 && ra == 1;
    if (rr_ok) {
        RUN("DLSS RR create 960x540->1920x1080 Quality", nvg_ngx_probe_rr_create(cmd, 960, 540, 1920, 1080, 2, (1 << 1) | (1 << 6)));
        if (r != 1) rr_ok = 0;
        /* RR is a temporal denoiser: NVG_RR_FRAMES (default 4, at most 64) frames, judged on the last one only */
        int rrn = getenv("NVG_RR_FRAMES") ? atoi(getenv("NVG_RR_FRAMES")) : 4; if (rrn < 1 || rrn > 64) rrn = 4;
        for (int i = 0; rr_ok && i < rrn; i++) {
            char l[64]; snprintf(l, sizeof l, "DLSS RR eval pattern #%d", i);
            RUN(l, nvg_ngx_probe_rr_eval(cmd, 1, i == 0));
            if (r != 1 || nvg_ngx_probe_rr_stats(&st)) { rr_ok = 0; break; }
            if (!ngx_stats_ok(l, &st, 0.10f) && i == rrn - 1) rr_ok = 0;
        }
        if (rr_ok && sustain) {
            int ok = 1;
            SUSTAIN_BEGIN();
            for (int i = 0; ok && i < sustain; i++) {
                char l[64]; snprintf(l, sizeof l, "DLSS RR eval sustain #%d", i);
                RUN(l, nvg_ngx_probe_rr_eval(cmd, 1, 0));
                if (r != 1) ok = 0;
            }
            double ms_rr = now_ms() - sus_t0;
            if (ok && (nvg_ngx_probe_rr_stats(&st) || !ngx_stats_ok("DLSS RR eval sustain last", &st, 0.10f))) ok = 0;
            sus_t0 = now_ms() - ms_rr;
            SUSTAIN_END("DLSS_RR_SUSTAIN", ok);
        }
        nvg_ngx_probe_rr_release();
    }
    printf("RT_PROBE DLSS_RR %s\n", rr_ok ? "PASS" : ra == 1 ? "MISMATCH" : "UNAVAILABLE");
    /* 5. Frame Generation and Multi Frame Generation (generated frames, measured on their own) */
    int fa = -1, fu = -1, finit = 0; unsigned fmin = 0, fmax = 0;
    r = nvg_ngx_probe_fg_caps(&fa, &fu, &fmin, &finit, &fmax);
    printf("DLSS FG caps -> 0x%x available=%d needs_update=%d min_driver=%u.%u init_result=0x%x multi_frame_count_max=%u\n", r, fa, fu, fmin >> 16, fmin & 0xffff, (unsigned)finit, fmax);
    int fg_ok = r == 1 && fa == 1, mfg_ok = fg_ok && fmax >= 3;
    if (fg_ok) {
        RUN("DLSS FG create 1920x1080 RGBA8", nvg_ngx_probe_fg_create(cmd, 1920, 1080, VK_FORMAT_R8G8B8A8_UNORM));
        if (r != 1) fg_ok = mfg_ok = 0;
        if (fg_ok) { RUN("DLSS FG eval reset (0->0)", nvg_ngx_probe_fg_eval(cmd, 0, 0, 1, 1, 1)); if (r != 1 || nvg_ngx_probe_fg_stats(&st)) fg_ok = mfg_ok = 0; else ngx_stats_ok("DLSS FG reset frame", &st, 1.0f); }
        if (fg_ok) {
            RUN("DLSS FG eval 0->16 (2x)", nvg_ngx_probe_fg_eval(cmd, 0, 16, 1, 1, 0));
            if (r != 1 || nvg_ngx_probe_fg_stats(&st) || !ngx_stats_ok("DLSS FG generated frame 1/1", &st, 0.05f)) fg_ok = 0;
        }
        if (fg_ok && sustain) {
            /* FG keeps the previous backbuffer itself: repeating 0 -> 16 makes its history 16 -> 16 and the output the current
             * frame (k1sus1). So the scene moves on 16 px per call, as a game's would: call i is 16(i+1) -> 16(i+2), the same
             * -16 px motion, and the reference (the 64 px periodic pattern at the midpoint) follows prev/cur. */
            int ok = 1;
            SUSTAIN_BEGIN();
            for (int i = 0; ok && i < sustain; i++) {
                char l[64]; snprintf(l, sizeof l, "DLSS FG eval %d->%d (2x) sustain #%d", 16 * (i + 1), 16 * (i + 2), i);
                RUN(l, nvg_ngx_probe_fg_eval(cmd, 16 * (i + 1), 16 * (i + 2), 1, 1, 0));
                if (r != 1) ok = 0;
            }
            double ms_fg = now_ms() - sus_t0;
            if (ok && (nvg_ngx_probe_fg_stats(&st) || !ngx_stats_ok("DLSS FG eval sustain last", &st, 0.05f))) ok = 0;
            sus_t0 = now_ms() - ms_fg;
            SUSTAIN_END("DLSS_FG_SUSTAIN", ok);
            /* MFG below starts from 16 -> 32: put the history back at 16 with a reset, as the checked sequence starts with one */
            RUN("DLSS FG eval reset (16->16) before MFG", nvg_ngx_probe_fg_eval(cmd, 16, 16, 1, 1, 1));
            if (r != 1) mfg_ok = 0;
        }
        for (unsigned i = 1; mfg_ok && i <= 3; i++) {
            char l[64]; snprintf(l, sizeof l, "DLSS MFG eval 16->32 (4x) frame %u/3", i);
            RUN(l, nvg_ngx_probe_fg_eval(cmd, 16, 32, 3, i, 0));
            if (r != 1 || nvg_ngx_probe_fg_stats(&st) || !ngx_stats_ok(l, &st, 0.05f)) mfg_ok = 0;
        }
        nvg_ngx_probe_fg_release();
    }
    printf("RT_PROBE DLSS_FG %s\n", fg_ok ? "PASS" : fa == 1 ? "MISMATCH" : "UNAVAILABLE");
    printf("RT_PROBE DLSS_MFG %s\n", mfg_ok ? "PASS" : fa == 1 && fmax >= 3 ? "MISMATCH" : "UNAVAILABLE");
#undef RUN
#undef SUSTAIN_BEGIN
#undef SUSTAIN_END
    vkDestroyCommandPool(dev, pool, NULL);
    gdpa = saved;
    if (!sr_ok || !dlaa_ok) rc = 1;
    return rc;
}

/* Stage 149 resource accounting (resource release and socket closing, Isaac 2026-12-04): this process's host
 * descriptors (all, and sockets), live RM descriptors (opened - closed), threads and resident size. */
static int (*g_rmstats)(uint64_t *);
static void res_mark_fwd(const char *label) { (void)res_mark(label); }
static struct res res_mark(const char *label) {
    struct res r = { -1, -1, -1, -1, -1 };
    int bytes = proc_pidinfo(getpid(), PROC_PIDLISTFDS, 0, NULL, 0);
    if (bytes > 0) {
        struct proc_fdinfo *fi = malloc((size_t)bytes * 2);
        if (fi) {
            bytes = proc_pidinfo(getpid(), PROC_PIDLISTFDS, 0, fi, bytes * 2);
            if (bytes > 0) {
                r.fds = bytes / (int)PROC_PIDLISTFD_SIZE; r.sockets = 0;
                /* which descriptors appeared or went away since the previous mark: number, kind and path */
                static struct { int fd; uint32_t type; char what[160]; } prev[512]; static int nprev = -1;
                static struct { int fd; uint32_t type; char what[160]; } cur[512]; int ncur = 0;
                for (int i = 0; i < r.fds; i++) {
                    if (fi[i].proc_fdtype == PROX_FDTYPE_SOCKET) r.sockets++;
                    if (ncur == 512) continue;
                    cur[ncur].fd = fi[i].proc_fd; cur[ncur].type = fi[i].proc_fdtype; snprintf(cur[ncur].what, sizeof cur[ncur].what, "-");
                    if (fi[i].proc_fdtype == PROX_FDTYPE_VNODE) {
                        struct vnode_fdinfowithpath vi;
                        if (proc_pidfdinfo(getpid(), fi[i].proc_fd, PROC_PIDFDVNODEPATHINFO, &vi, sizeof vi) == (int)sizeof vi)
                            snprintf(cur[ncur].what, sizeof cur[ncur].what, "%s", vi.pvip.vip_path);
                    } else if (fi[i].proc_fdtype == PROX_FDTYPE_SOCKET) {
                        struct socket_fdinfo si;
                        if (proc_pidfdinfo(getpid(), fi[i].proc_fd, PROC_PIDFDSOCKETINFO, &si, sizeof si) == (int)sizeof si)
                            snprintf(cur[ncur].what, sizeof cur[ncur].what, "family=%d type=%d%s%s", si.psi.soi_family, si.psi.soi_type,
                                     si.psi.soi_family == AF_UNIX ? " path=" : "", si.psi.soi_family == AF_UNIX ? si.psi.soi_proto.pri_un.unsi_addr.ua_sun.sun_path : "");
                    }
                    ncur++;
                }
                if (nprev >= 0) {
                    for (int a = 0; a < ncur; a++) { int seen = 0; for (int b = 0; b < nprev; b++) if (prev[b].fd == cur[a].fd && prev[b].type == cur[a].type && !strcmp(prev[b].what, cur[a].what)) seen = 1;
                        if (!seen) printf("RES_FD %s + fd=%d type=%u %s\n", label, cur[a].fd, cur[a].type, cur[a].what); }
                    for (int b = 0; b < nprev; b++) { int seen = 0; for (int a = 0; a < ncur; a++) if (prev[b].fd == cur[a].fd && prev[b].type == cur[a].type && !strcmp(prev[b].what, cur[a].what)) seen = 1;
                        if (!seen) printf("RES_FD %s - fd=%d type=%u %s\n", label, prev[b].fd, prev[b].type, prev[b].what); }
                }
                memcpy(prev, cur, sizeof cur[0] * (size_t)ncur); nprev = ncur;
            }
            free(fi);
        }
    }
    thread_act_array_t th; mach_msg_type_number_t nth = 0;
    if (task_threads(mach_task_self(), &th, &nth) == KERN_SUCCESS) {
        r.threads = (int)nth;
        for (mach_msg_type_number_t i = 0; i < nth; i++) mach_port_deallocate(mach_task_self(), th[i]);
        vm_deallocate(mach_task_self(), (vm_address_t)th, nth * sizeof *th);
    }
    struct mach_task_basic_info ti; mach_msg_type_number_t cnt = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, (task_info_t)&ti, &cnt) == KERN_SUCCESS) r.rss_mb = ti.resident_size / 1048576.0;
    uint64_t st[7] = { 0 };
    if (g_rmstats && !g_rmstats(st)) r.rm_live = (long long)st[0] - (long long)st[1];
    printf("RES %s fds=%d sockets=%d rm_live=%lld threads=%d rss_mb=%.1f\n", label, r.fds, r.sockets, r.rm_live, r.threads, r.rss_mb);
    fflush(stdout); return r;
}

static int ngx_check(void) {
    if (!g_dlopen || !g_dlsym) { printf("RT_PROBE FAIL facade without guest dlopen\n"); return 2; }
    double t0 = now_ms();
    void *h = g_dlopen("libnvg_ngx_probe.so");
    show_optional("after_ngxprobe_dlopen");
    if (!h) { printf("RT_PROBE NGX_REFUSED probe dlopen %s\n", g_dlerror ? g_dlerror() : "?"); return 4; }
    printf("ngx probe dlopen in %.1f ms\n", now_ms() - t0);
#define G(T, n) T n = (T)g_dlsym(h, #n); if (!n) { printf("RT_PROBE NGX_FAIL missing %s\n", #n); return 2; }
    typedef int (*f_ext)(unsigned *, const char ***, unsigned *, const char ***);
    typedef int (*f_init)(VkInstance, VkPhysicalDevice, VkDevice, PFN_vkGetInstanceProcAddr, PFN_vkGetDeviceProcAddr, const char *, const char *);
    typedef int (*f_caps)(int *, int *, unsigned *); typedef int (*f_v)(void); typedef const char *(*f_s)(void);
    G(f_ext, nvg_ngx_probe_required_extensions) G(f_init, nvg_ngx_probe_init) G(f_caps, nvg_ngx_probe_dlss_caps)
    G(f_v, nvg_ngx_probe_shutdown) G(f_s, nvg_ngx_probe_sdk_version)
#undef G
    printf("NGX SDK %s\n", nvg_ngx_probe_sdk_version());
    unsigned ni = 0, nd = 0; const char **ie = NULL, **de = NULL;
    int er = nvg_ngx_probe_required_extensions(&ni, &ie, &nd, &de);
    printf("NGX required extensions rc=0x%x instance=%u device=%u\n", er, ni, nd);
    for (unsigned i = 0; i < ni; i++) printf("NGX_INSTANCE_EXTENSION %s\n", ie[i]);
    for (unsigned i = 0; i < nd; i++) printf("NGX_DEVICE_EXTENSION %s\n", de[i]);
    if (er != 1) { printf("RT_PROBE NGX_FAIL required extensions 0x%x\n", er); return 1; }
    /* NGX's own instance and device, with exactly the extensions it asks for */
    PFN_vkCreateInstance ci = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
    VkApplicationInfo ai = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, "xnu-nvg-ngx-probe", 1, "xnu-nvg", 1, VK_API_VERSION_1_3 };
    VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &ai, 0, NULL, ni, ie };
    VkInstance ni_inst; VkResult r = ci(&ici, NULL, &ni_inst);
    printf("vkCreateInstance(NGX %u extensions) -> %d\n", ni, r);
    if (r) { printf("RT_PROBE NGX_REFUSED vkCreateInstance %d\n", r); return 4; }
    PFN_vkEnumeratePhysicalDevices epd = (PFN_vkEnumeratePhysicalDevices)gipa(ni_inst, "vkEnumeratePhysicalDevices");
    VkPhysicalDevice npd; uint32_t n = 1;
    if (epd(ni_inst, &n, &npd) || n != 1) { printf("RT_PROBE NGX_FAIL physical device\n"); return 2; }
    VkInstance saved_inst = inst; VkPhysicalDevice saved_pd = pd; inst = ni_inst; pd = npd;
    VkPhysicalDeviceVulkan12Features v12 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
    v12.bufferDeviceAddress = VK_TRUE;
    VkPhysicalDeviceFeatures2 f2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &v12 };
    VkDevice dev; int ok = create_device(de, nd, &f2, &dev, &r);
    show_optional("after_ngx_device");
    int rc = 0;
    if (!ok) { printf("RT_PROBE NGX_REFUSED vkCreateDevice %d\n", r); rc = 4; goto out; }
    PFN_vkGetDeviceProcAddr ngdpa = (PFN_vkGetDeviceProcAddr)gipa(ni_inst, "vkGetDeviceProcAddr");
    const char *app = getenv("NVG_NGX_APP_DIR"), *snip = getenv("NVG_NGX_SNIPPET_DIR");
    if (!app || !snip) { printf("RT_PROBE NGX_FAIL NVG_NGX_APP_DIR/NVG_NGX_SNIPPET_DIR unset\n"); rc = 2; goto dev_out; }
    fence_mark("before_ngx_init");
    t0 = now_ms();
    int ir = nvg_ngx_probe_init(ni_inst, npd, dev, (PFN_vkGetInstanceProcAddr)gipa, ngdpa, app, snip);
    printf("NVSDK_NGX_VULKAN_Init -> 0x%x in %.1f ms\n", ir, now_ms() - t0); fflush(stdout);
    fence_mark("after_ngx_init");
    show_optional("after_ngx_init");
    if (ir != 1) { printf("RT_PROBE NGX_INIT_FAIL 0x%x\n", ir); rc = 1; goto dev_out; }
    int avail = -1, upd = -1; unsigned mind = 0;
    int cr = nvg_ngx_probe_dlss_caps(&avail, &upd, &mind);
    printf("DLSS SR caps rc=0x%x available=%d needs_update=%d min_driver=%u.%u\n", cr, avail, upd, mind >> 16, mind & 0xffff);
    printf("RT_PROBE NGX_INIT PASS\n");
    printf("RT_PROBE DLSS_SR_AVAILABLE %s\n", cr == 1 && avail == 1 ? "YES" : "NO");
    if (cr != 1 || avail != 1) rc = 1;
    else if (want('8')) { int k = dlss_sr_run(h, dev, ngdpa); if (k > rc) rc = k; }
    if (cr == 1 && avail == 1 && want('9')) { int k = ngx_v2_run(h, dev, ngdpa); if (k > rc) rc = k; }
    int sr = nvg_ngx_probe_shutdown();
    fence_mark("after_ngx_shutdown");
    printf("NVSDK_NGX_VULKAN_Shutdown1 -> 0x%x\n", sr);
dev_out:
    { PFN_vkDestroyDevice dd = (PFN_vkDestroyDevice)gipa(ni_inst, "vkDestroyDevice"); dd(dev, NULL); }
out:
    { PFN_vkDestroyInstance di = (PFN_vkDestroyInstance)gipa(ni_inst, "vkDestroyInstance"); di(ni_inst, NULL); }
    inst = saved_inst; pd = saved_pd;
    return rc;
}

int main(int argc, char **argv) {
    const char *lib = argc > 1 ? argv[1] : "build/libnvg_vulkan.dylib";
    if (getenv("NVG_PROBE_PHASES")) phases = getenv("NVG_PROBE_PHASES");
    fence_mark("start");
    void *h = dlopen(lib, RTLD_NOW | RTLD_LOCAL);
    if (!h) { printf("RT_PROBE FAIL dlopen %s\n", dlerror()); return 2; }
    VkResult (*neg)(uint32_t *) = (VkResult (*)(uint32_t *))dlsym(h, "vk_icdNegotiateLoaderICDInterfaceVersion");
    gipa = (PFN_icd_gipa)dlsym(h, "vk_icdGetInstanceProcAddr");
    optional_state = (int (*)(char *, size_t))dlsym(h, "nvg_backend_optional_v1");
    const char *(*identity)(void) = (const char *(*)(void))dlsym(h, "nvg_backend_identity_v1");
    int (*rmstats)(uint64_t *) = (int (*)(uint64_t *))dlsym(h, "nvg_backend_rm_stats_v1");
    g_rmstats = rmstats;
    g_dlopen = (void *(*)(const char *))dlsym(h, "nvg_backend_guest_dlopen_v1");
    g_dlsym = (void *(*)(void *, const char *))dlsym(h, "nvg_backend_guest_dlsym_v1");
    g_dlerror = (const char *(*)(void))dlsym(h, "nvg_backend_guest_dlerror_v1");
    if (!neg || !gipa || !optional_state || !identity) { printf("RT_PROBE FAIL facade exports (Stage 146 build?)\n"); return 2; }
    uint32_t v = 5; VkResult r = neg(&v);
    if (r) { const char *(*err)(void) = (const char *(*)(void))dlsym(h, "nvg_backend_error_v1"); printf("RT_PROBE FAIL load: %s\n", err ? err() : "?"); return 2; }
    printf("identity=%s\n", identity());
    show_optional("P0_loaded");
    if (!optional_is("deferred")) { printf("RT_PROBE FAIL optional module is not deferred after load\n"); return 2; }
    PFN_vkCreateInstance ci = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
    VkApplicationInfo ai = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, "xnu-nvg-rt-probe", 1, "xnu-nvg", 1, VK_API_VERSION_1_3 };
    VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &ai, 0, NULL, 0, NULL };
    if (!ci || (r = ci(&ici, NULL, &inst))) { printf("RT_PROBE FAIL vkCreateInstance %d\n", r); return 2; }
    I(vkEnumeratePhysicalDevices) I(vkGetPhysicalDeviceProperties2) I(vkGetPhysicalDeviceFeatures2) I(vkGetPhysicalDeviceQueueFamilyProperties)
    I(vkGetPhysicalDeviceMemoryProperties) I(vkEnumerateDeviceExtensionProperties) I(vkDestroyInstance) I(vkGetDeviceProcAddr) I(vkDestroyDevice)
    uint32_t n = 1; if (vkEnumeratePhysicalDevices(inst, &n, &pd) || n != 1) { printf("RT_PROBE FAIL physical device\n"); return 2; }
    VkPhysicalDeviceDriverProperties drv = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES };
    VkPhysicalDeviceProperties2 p2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &drv };
    vkGetPhysicalDeviceProperties2(pd, &p2);
    printf("device=%s id=%04x:%04x api=%u.%u.%u driver=%s %s\n", p2.properties.deviceName, p2.properties.vendorID, p2.properties.deviceID,
           VK_API_VERSION_MAJOR(p2.properties.apiVersion), VK_API_VERSION_MINOR(p2.properties.apiVersion), VK_API_VERSION_PATCH(p2.properties.apiVersion), drv.driverName, drv.driverInfo);
    if (p2.properties.vendorID != 0x10de || drv.driverID != VK_DRIVER_ID_NVIDIA_PROPRIETARY) { printf("RT_PROBE FAIL not the proprietary NVIDIA driver\n"); return 2; }
    vkGetPhysicalDeviceMemoryProperties(pd, &mp);
    uint32_t qn = 8; VkQueueFamilyProperties qf[8]; vkGetPhysicalDeviceQueueFamilyProperties(pd, &qn, qf);
    fam = UINT32_MAX; for (uint32_t i = 0; i < qn; i++) if ((qf[i].queueFlags & 3) == 3) { fam = i; break; }
    for (uint32_t i = 0; i < qn; i++) printf("QUEUE_FAMILY %u flags=0x%x count=%u timestampBits=%u\n", i, qf[i].queueFlags, qf[i].queueCount, qf[i].timestampValidBits);
    if (fam == UINT32_MAX) { printf("RT_PROBE FAIL no graphics+compute family\n"); return 2; }
    if (want('1')) {   /* full extension list and feature structs (group E's capability table) */
        uint32_t ne = 0; vkEnumerateDeviceExtensionProperties(pd, NULL, &ne, NULL);
        VkExtensionProperties *ex = calloc(ne, sizeof *ex); vkEnumerateDeviceExtensionProperties(pd, NULL, &ne, ex);
        for (uint32_t i = 0; i < ne; i++) printf("DEVICE_EXTENSION %s %u\n", ex[i].extensionName, ex[i].specVersion);
        free(ex);
#define F(T, S) T f_##T = { S };
        F(VkPhysicalDeviceVulkan11Features, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES)
        F(VkPhysicalDeviceVulkan12Features, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES)
        F(VkPhysicalDeviceVulkan13Features, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES)
        F(VkPhysicalDeviceAccelerationStructureFeaturesKHR, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR)
        F(VkPhysicalDeviceRayQueryFeaturesKHR, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR)
        F(VkPhysicalDeviceRayTracingPipelineFeaturesKHR, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_FEATURES_KHR)
        F(VkPhysicalDeviceMeshShaderFeaturesEXT, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT)
        F(VkPhysicalDeviceDescriptorBufferFeaturesEXT, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_BUFFER_FEATURES_EXT)
        F(VkPhysicalDeviceShaderObjectFeaturesEXT, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_OBJECT_FEATURES_EXT)
        F(VkPhysicalDevicePipelineBinaryFeaturesKHR, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_BINARY_FEATURES_KHR)
        F(VkPhysicalDeviceCooperativeMatrixFeaturesKHR, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COOPERATIVE_MATRIX_FEATURES_KHR)
        F(VkPhysicalDeviceFragmentShadingRateFeaturesKHR, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_FEATURES_KHR)
        F(VkPhysicalDeviceExtendedDynamicState3FeaturesEXT, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_FEATURES_EXT)
#undef F
        /* query each struct alone: an unknown sType in a chain must not hide the others */
        struct { const char *name; void *s; size_t size; } fs[] = {
#define E(T) { #T, &f_##T, sizeof f_##T },
            E(VkPhysicalDeviceVulkan11Features) E(VkPhysicalDeviceVulkan12Features) E(VkPhysicalDeviceVulkan13Features)
            E(VkPhysicalDeviceAccelerationStructureFeaturesKHR) E(VkPhysicalDeviceRayQueryFeaturesKHR) E(VkPhysicalDeviceRayTracingPipelineFeaturesKHR)
            E(VkPhysicalDeviceMeshShaderFeaturesEXT) E(VkPhysicalDeviceDescriptorBufferFeaturesEXT) E(VkPhysicalDeviceShaderObjectFeaturesEXT)
            E(VkPhysicalDevicePipelineBinaryFeaturesKHR) E(VkPhysicalDeviceCooperativeMatrixFeaturesKHR) E(VkPhysicalDeviceFragmentShadingRateFeaturesKHR)
            E(VkPhysicalDeviceExtendedDynamicState3FeaturesEXT)
#undef E
        };
        VkPhysicalDeviceFeatures2 base = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
        vkGetPhysicalDeviceFeatures2(pd, &base);
        printf("FEATURES VkPhysicalDeviceFeatures ");
        for (size_t i = 0; i < sizeof base.features / sizeof(VkBool32); i++) putchar(((VkBool32 *)&base.features)[i] ? '1' : '0');
        putchar('\n');
        for (size_t i = 0; i < sizeof fs / sizeof fs[0]; i++) {
            VkPhysicalDeviceFeatures2 one = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, fs[i].s };
            vkGetPhysicalDeviceFeatures2(pd, &one);
            dump_bools(fs[i].name, fs[i].s, fs[i].size);
        }
        fflush(stdout);
        show_optional("P1_after_feature_queries");
    }
    int rc = 0;
    if (want('2')) {
        VkDevice dev; if (!create_device(NULL, 0, NULL, &dev, &r)) { printf("RT_PROBE FAIL plain vkCreateDevice %d\n", r); return 2; }
        vkDestroyDevice(dev, NULL);
        show_optional("P2_after_plain_device");
        if (!optional_is("deferred")) { printf("RT_PROBE FAIL a device without RT/NVX initialised libcuda\n"); return 1; }
        printf("RT_PROBE NO_RT_NO_CUDA PASS\n");
    }
    if (want('3')) { int k = ray_tracing(0); if (k > rc) rc = k; }
    if (want('4')) { int k = binary_import(); if (k > rc) rc = k; }
    if (want('5')) { int k = ray_tracing(1); if (k > rc) rc = k; }
    if (want('6')) { int k = nvml_check(); if (k > rc) rc = k; }
    if (getenv("NVG_PROBE_PHASES") && want('c')) { int k = cuda_latency(); if (k > rc) rc = k; }
    if (getenv("NVG_PROBE_PHASES") && want('m')) { int k = cuda_mem_phase(); if (k > rc) rc = k; }      /* CUDA memory API: pinned, async, managed */
    if (getenv("NVG_PROBE_PHASES") && want('a')) { int k = cuda_api_phase(); if (k > rc) rc = k; }      /* the rest of the CUDA driver API */
    if (getenv("NVG_PROBE_PHASES") && want('v')) { int k = cuda_vk_phase(); if (k > rc) rc = k; }       /* CUDA <-> Vulkan: external memory and semaphores */
    if (getenv("NVG_PROBE_PHASES") && want('o')) { int k = optix_phase(); if (k > rc) rc = k; }   /* OptiX: RT cores on libcuda's context */
    if (getenv("NVG_PROBE_PHASES") && want('i')) { int k = cuda_img_phase(); if (k > rc) rc = k; }      /* CUDA as a frame interpolator uses it: images, graphs, a shared queue */
    if (want('7')) {
        /* NVG_NGX_CYCLES=K (1..20): the whole NGX stack K times (instance, device, NGX init, features, shutdown,
         * device and instance destroyed). From the second cycle on, descriptors, sockets, live RM descriptors and
         * threads must come back to the same values: a cycle that leaves anything behind is a LEAK. */
        int cycles = getenv("NVG_NGX_CYCLES") ? atoi(getenv("NVG_NGX_CYCLES")) : 1; if (cycles < 1 || cycles > 20) cycles = 1;
        struct res first = res_mark("before_ngx"), second = first, last = first;
        for (int c = 1; c <= cycles; c++) {
            printf("NGX_CYCLE %d/%d\n", c, cycles); fflush(stdout);
            int k = ngx_check(); if (k > rc) rc = k;
            char l[32]; snprintf(l, sizeof l, "after_ngx_cycle_%d", c); last = res_mark(l);
            if (c == 2) second = last;
            if (k) break;
        }
        if (cycles >= 3) {
            int same = last.fds == second.fds && last.sockets == second.sockets && last.rm_live == second.rm_live && last.threads == second.threads;
            printf("RT_PROBE NGX_CYCLES %s cycles=%d fds %d->%d sockets %d->%d rm_live %lld->%lld threads %d->%d rss_mb %.1f->%.1f (cycle 2 -> %d)\n",
                   same ? "PASS" : "LEAK", cycles, second.fds, last.fds, second.sockets, last.sockets, second.rm_live, last.rm_live,
                   second.threads, last.threads, second.rss_mb, last.rss_mb, cycles);
            if (!same && !rc) rc = 1;
        }
        (void)first;
    }
    show_optional("final");
    vkDestroyInstance(inst, NULL);
    uint64_t st[7] = { 0 };
    if (rmstats && !rmstats(st)) printf("rm_descriptors opened=%llu closed=%llu open_failed=%llu close_failed=%llu\n",
                                        (unsigned long long)st[0], (unsigned long long)st[1], (unsigned long long)st[3], (unsigned long long)st[4]);
    res_mark("done");
    fence_mark("done");
    printf("RT_PROBE DONE rc=%d\n", rc);
    return rc;
}
