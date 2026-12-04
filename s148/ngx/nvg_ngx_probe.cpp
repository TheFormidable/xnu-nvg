// nvg_ngx_probe: sonda mínima de NGX/DLSS (Vulkan) para xnu-nvg.
// Enlaza estáticamente libnvsdk_ngx.a del DLSS SDK 310.9.16 (NVIDIA/DLSS, tag v310.9.16).
// No usa libvulkan: todas las funciones Vulkan se obtienen con los proc addr que pasa la app.
//
// API C exportada (ver nvg_ngx_probe.h). Todas devuelven el NVSDK_NGX_Result (1 = éxito,
// 0xBAD00000+ = error) salvo que se indique otra cosa. NVG_NGX_LOG=0/1/2 fija el nivel de log
// de NGX (por defecto 1); los mensajes van a stderr con el prefijo "[ngx]".

#define VK_NO_PROTOTYPES 1
#include <vulkan/vulkan.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <string>

#include "nvsdk_ngx.h"
#include "nvsdk_ngx_vk.h"
#include "nvsdk_ngx_helpers.h"
#include "nvsdk_ngx_helpers_vk.h"

#define API extern "C" __attribute__((visibility("default")))

namespace {

struct ProbeState {
    VkInstance inst = VK_NULL_HANDLE;
    VkPhysicalDevice pd = VK_NULL_HANDLE;
    VkDevice dev = VK_NULL_HANDLE;
    PFN_vkGetInstanceProcAddr gipa = nullptr;
    PFN_vkGetDeviceProcAddr gdpa = nullptr;
    bool inited = false;
    NVSDK_NGX_Parameter *caps = nullptr;
    NVSDK_NGX_Parameter *params = nullptr;
    NVSDK_NGX_Handle *dlss = nullptr;
    std::wstring appDataW, snippetW;
    const wchar_t *pathList[1] = {nullptr};

    // Recursos del eval
    struct Img { VkImage img = VK_NULL_HANDLE; VkDeviceMemory mem = VK_NULL_HANDLE; VkImageView view = VK_NULL_HANDLE;
                 VkFormat fmt = VK_FORMAT_UNDEFINED; uint32_t w = 0, h = 0; };
    Img color, mv, depth, out;
    VkBuffer rb = VK_NULL_HANDLE; VkDeviceMemory rbMem = VK_NULL_HANDLE; VkDeviceSize rbSize = 0;
    bool evalRecorded = false;

    // Funciones Vulkan
    PFN_vkGetPhysicalDeviceMemoryProperties GetPhysicalDeviceMemoryProperties = nullptr;
    PFN_vkCreateImage CreateImage = nullptr;
    PFN_vkDestroyImage DestroyImage = nullptr;
    PFN_vkGetImageMemoryRequirements GetImageMemoryRequirements = nullptr;
    PFN_vkAllocateMemory AllocateMemory = nullptr;
    PFN_vkFreeMemory FreeMemory = nullptr;
    PFN_vkBindImageMemory BindImageMemory = nullptr;
    PFN_vkCreateImageView CreateImageView = nullptr;
    PFN_vkDestroyImageView DestroyImageView = nullptr;
    PFN_vkCreateBuffer CreateBuffer = nullptr;
    PFN_vkDestroyBuffer DestroyBuffer = nullptr;
    PFN_vkGetBufferMemoryRequirements GetBufferMemoryRequirements = nullptr;
    PFN_vkBindBufferMemory BindBufferMemory = nullptr;
    PFN_vkMapMemory MapMemory = nullptr;
    PFN_vkUnmapMemory UnmapMemory = nullptr;
    PFN_vkCmdPipelineBarrier CmdPipelineBarrier = nullptr;
    PFN_vkCmdClearColorImage CmdClearColorImage = nullptr;
    PFN_vkCmdCopyImageToBuffer CmdCopyImageToBuffer = nullptr;
};

ProbeState g;

int logLevelFromEnv() {
    const char *e = getenv("NVG_NGX_LOG");
    if (!e) return NVSDK_NGX_LOGGING_LEVEL_ON;
    int v = atoi(e);
    if (v < 0) v = 0;
    if (v > 2) v = 2;
    return v;
}

void NVSDK_CONV logCb(const char *msg, NVSDK_NGX_Logging_Level lvl, NVSDK_NGX_Feature src) {
    fprintf(stderr, "[ngx] (lvl %d feat %d) %s", (int)lvl, (int)src, msg ? msg : "(null)");
    size_t n = msg ? strlen(msg) : 0;
    if (n == 0 || msg[n - 1] != '\n') fputc('\n', stderr);
}

std::wstring widen(const char *s) {
    std::wstring w;
    if (!s) return w;
    size_t n = mbstowcs(nullptr, s, 0);
    if (n == (size_t)-1) { for (const char *p = s; *p; ++p) w.push_back((wchar_t)(unsigned char)*p); return w; }
    w.resize(n);
    mbstowcs(&w[0], s, n);
    return w;
}

bool loadVk() {
#define LI(n) g.n = (PFN_vk##n)g.gipa(g.inst, "vk" #n); if (!g.n) { fprintf(stderr, "[nvg_ngx_probe] falta vk" #n "\n"); return false; }
#define LD(n) g.n = (PFN_vk##n)g.gdpa(g.dev, "vk" #n); if (!g.n) { fprintf(stderr, "[nvg_ngx_probe] falta vk" #n "\n"); return false; }
    LI(GetPhysicalDeviceMemoryProperties)
    LD(CreateImage) LD(DestroyImage) LD(GetImageMemoryRequirements) LD(AllocateMemory) LD(FreeMemory)
    LD(BindImageMemory) LD(CreateImageView) LD(DestroyImageView) LD(CreateBuffer) LD(DestroyBuffer)
    LD(GetBufferMemoryRequirements) LD(BindBufferMemory) LD(MapMemory) LD(UnmapMemory)
    LD(CmdPipelineBarrier) LD(CmdClearColorImage) LD(CmdCopyImageToBuffer)
#undef LI
#undef LD
    return true;
}

int findMemType(uint32_t bits, VkMemoryPropertyFlags want) {
    VkPhysicalDeviceMemoryProperties mp;
    g.GetPhysicalDeviceMemoryProperties(g.pd, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; ++i)
        if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & want) == want) return (int)i;
    return -1;
}

VkResult makeImage(ProbeState::Img &im, VkFormat fmt, uint32_t w, uint32_t h) {
    im.fmt = fmt; im.w = w; im.h = h;
    VkImageCreateInfo ci = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.imageType = VK_IMAGE_TYPE_2D;
    ci.format = fmt;
    ci.extent = {w, h, 1};
    ci.mipLevels = 1;
    ci.arrayLayers = 1;
    ci.samples = VK_SAMPLE_COUNT_1_BIT;
    ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
               VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    ci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkResult r = g.CreateImage(g.dev, &ci, nullptr, &im.img);
    if (r != VK_SUCCESS) return r;
    VkMemoryRequirements mr;
    g.GetImageMemoryRequirements(g.dev, im.img, &mr);
    int mt = findMemType(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (mt < 0) return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = mr.size;
    ai.memoryTypeIndex = (uint32_t)mt;
    r = g.AllocateMemory(g.dev, &ai, nullptr, &im.mem);
    if (r != VK_SUCCESS) return r;
    r = g.BindImageMemory(g.dev, im.img, im.mem, 0);
    if (r != VK_SUCCESS) return r;
    VkImageViewCreateInfo vi = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = im.img;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = fmt;
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    return g.CreateImageView(g.dev, &vi, nullptr, &im.view);
}

void freeImage(ProbeState::Img &im) {
    if (im.view) g.DestroyImageView(g.dev, im.view, nullptr);
    if (im.img) g.DestroyImage(g.dev, im.img, nullptr);
    if (im.mem) g.FreeMemory(g.dev, im.mem, nullptr);
    im = ProbeState::Img();
}

void freeEvalResources() {
    if (!g.dev || !g.DestroyImage) return;
    freeImage(g.color); freeImage(g.mv); freeImage(g.depth); freeImage(g.out);
    if (g.rb) g.DestroyBuffer(g.dev, g.rb, nullptr);
    if (g.rbMem) g.FreeMemory(g.dev, g.rbMem, nullptr);
    g.rb = VK_NULL_HANDLE; g.rbMem = VK_NULL_HANDLE; g.rbSize = 0;
    g.evalRecorded = false;
}

VkImageMemoryBarrier barrier(VkImage img, VkImageLayout from, VkImageLayout to, VkAccessFlags src, VkAccessFlags dst) {
    VkImageMemoryBarrier b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcAccessMask = src; b.dstAccessMask = dst;
    b.oldLayout = from; b.newLayout = to;
    b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED; b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = img;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    return b;
}

const uint32_t kInW = 960, kInH = 540, kOutW = 1920, kOutH = 1080;

} // namespace

#include "nvg_ngx_probe.h"

API int nvg_ngx_probe_init(VkInstance instance, VkPhysicalDevice pd, VkDevice device,
                           PFN_vkGetInstanceProcAddr gipa, PFN_vkGetDeviceProcAddr gdpa,
                           const char *app_data_dir, const char *snippet_dir) {
    if (g.inited) return NVSDK_NGX_Result_Success;
    g.inst = instance; g.pd = pd; g.dev = device; g.gipa = gipa; g.gdpa = gdpa;
    g.appDataW = widen(app_data_dir ? app_data_dir : ".");
    NVSDK_NGX_FeatureCommonInfo fci;
    memset(&fci, 0, sizeof(fci));
    if (snippet_dir && *snippet_dir) {
        g.snippetW = widen(snippet_dir);
        g.pathList[0] = g.snippetW.c_str();
        fci.PathListInfo.Path = g.pathList;
        fci.PathListInfo.Length = 1;
    }
    fci.LoggingInfo.LoggingCallback = logCb;
    fci.LoggingInfo.MinimumLoggingLevel = (NVSDK_NGX_Logging_Level)logLevelFromEnv();
    fci.LoggingInfo.DisableOtherLoggingSinks = false;

    NVSDK_NGX_Result r = NVSDK_NGX_VULKAN_Init_with_ProjectID(
        "5d3c6f0e-6a4b-4e43-9c7b-0b8f1e2a9c11", NVSDK_NGX_ENGINE_TYPE_CUSTOM, "1.0",
        g.appDataW.c_str(), instance, pd, device, gipa, gdpa, &fci, NVSDK_NGX_Version_API);
    fprintf(stderr, "[nvg_ngx_probe] NVSDK_NGX_VULKAN_Init_with_ProjectID -> 0x%08x\n", (unsigned)r);
    if (NVSDK_NGX_SUCCEED(r)) g.inited = true;
    return (int)r;
}

API int nvg_ngx_probe_dlss_caps(int *available, int *needs_update, unsigned *min_driver) {
    if (!g.inited) return (int)NVSDK_NGX_Result_FAIL_NotInitialized;
    if (!g.caps) {
        NVSDK_NGX_Result r = NVSDK_NGX_VULKAN_GetCapabilityParameters(&g.caps);
        fprintf(stderr, "[nvg_ngx_probe] GetCapabilityParameters -> 0x%08x\n", (unsigned)r);
        if (NVSDK_NGX_FAILED(r)) { g.caps = nullptr; return (int)r; }
    }
    int avail = 0, upd = 0, initRes = 0;
    unsigned maj = 0, min = 0;
    NVSDK_NGX_Result r1 = NVSDK_NGX_Parameter_GetI(g.caps, NVSDK_NGX_Parameter_SuperSampling_Available, &avail);
    NVSDK_NGX_Parameter_GetI(g.caps, NVSDK_NGX_Parameter_SuperSampling_NeedsUpdatedDriver, &upd);
    NVSDK_NGX_Parameter_GetUI(g.caps, NVSDK_NGX_Parameter_SuperSampling_MinDriverVersionMajor, &maj);
    NVSDK_NGX_Parameter_GetUI(g.caps, NVSDK_NGX_Parameter_SuperSampling_MinDriverVersionMinor, &min);
    NVSDK_NGX_Parameter_GetI(g.caps, NVSDK_NGX_Parameter_SuperSampling_FeatureInitResult, &initRes);
    fprintf(stderr, "[nvg_ngx_probe] DLSS SR: Available=%d NeedsUpdatedDriver=%d MinDriver=%u.%u FeatureInitResult=0x%08x\n",
            avail, upd, maj, min, (unsigned)initRes);
    if (available) *available = avail;
    if (needs_update) *needs_update = upd;
    if (min_driver) *min_driver = (maj << 16) | (min & 0xffff);
    return (int)r1;
}

API int nvg_ngx_probe_dlss_create(VkCommandBuffer cmd) {
    if (!g.inited) return (int)NVSDK_NGX_Result_FAIL_NotInitialized;
    if (g.dlss) return NVSDK_NGX_Result_Success;
    if (!g.params) {
        NVSDK_NGX_Result r = NVSDK_NGX_VULKAN_AllocateParameters(&g.params);
        if (NVSDK_NGX_FAILED(r)) { g.params = nullptr; return (int)r; }
    }
    NVSDK_NGX_DLSS_Create_Params cp;
    memset(&cp, 0, sizeof(cp));
    cp.Feature.InWidth = kInW;
    cp.Feature.InHeight = kInH;
    cp.Feature.InTargetWidth = kOutW;
    cp.Feature.InTargetHeight = kOutH;
    cp.Feature.InPerfQualityValue = NVSDK_NGX_PerfQuality_Value_MaxPerf;
    cp.InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_MVLowRes | NVSDK_NGX_DLSS_Feature_Flags_AutoExposure;
    NVSDK_NGX_Result r = NGX_VULKAN_CREATE_DLSS_EXT1(g.dev, cmd, 1, 1, &g.dlss, g.params, &cp);
    fprintf(stderr, "[nvg_ngx_probe] CreateFeature1(SuperSampling %ux%u -> %ux%u) -> 0x%08x\n",
            kInW, kInH, kOutW, kOutH, (unsigned)r);
    if (NVSDK_NGX_FAILED(r)) g.dlss = nullptr;
    return (int)r;
}

API int nvg_ngx_probe_dlss_eval(VkCommandBuffer cmd) {
    if (!g.dlss) return (int)NVSDK_NGX_Result_FAIL_FeatureNotFound;
    if (!g.CreateImage && !loadVk()) return (int)NVSDK_NGX_Result_FAIL_PlatformError;
    freeEvalResources();
    VkResult vr;
    if ((vr = makeImage(g.color, VK_FORMAT_R16G16B16A16_SFLOAT, kInW, kInH)) != VK_SUCCESS ||
        (vr = makeImage(g.mv, VK_FORMAT_R16G16_SFLOAT, kInW, kInH)) != VK_SUCCESS ||
        (vr = makeImage(g.depth, VK_FORMAT_R32_SFLOAT, kInW, kInH)) != VK_SUCCESS ||
        (vr = makeImage(g.out, VK_FORMAT_R16G16B16A16_SFLOAT, kOutW, kOutH)) != VK_SUCCESS) {
        fprintf(stderr, "[nvg_ngx_probe] crear imágenes -> VkResult %d\n", (int)vr);
        freeEvalResources();
        return (int)NVSDK_NGX_Result_FAIL_OutOfGPUMemory;
    }
    // Buffer de lectura (host visible) para la salida 1920x1080 RGBA16F.
    g.rbSize = (VkDeviceSize)kOutW * kOutH * 8;
    VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = g.rbSize;
    bi.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (g.CreateBuffer(g.dev, &bi, nullptr, &g.rb) != VK_SUCCESS) { freeEvalResources(); return (int)NVSDK_NGX_Result_FAIL_OutOfGPUMemory; }
    VkMemoryRequirements mr;
    g.GetBufferMemoryRequirements(g.dev, g.rb, &mr);
    int mt = findMemType(mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = mr.size;
    ai.memoryTypeIndex = (uint32_t)(mt < 0 ? 0 : mt);
    if (mt < 0 || g.AllocateMemory(g.dev, &ai, nullptr, &g.rbMem) != VK_SUCCESS ||
        g.BindBufferMemory(g.dev, g.rb, g.rbMem, 0) != VK_SUCCESS) { freeEvalResources(); return (int)NVSDK_NGX_Result_FAIL_OutOfGPUMemory; }

    // UNDEFINED -> GENERAL y valores conocidos: color (0.25,0.5,0.75,1), MV 0, depth 0.5, salida 0.
    VkImageMemoryBarrier pre[4] = {
        barrier(g.color.img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT),
        barrier(g.mv.img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT),
        barrier(g.depth.img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT),
        barrier(g.out.img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT)};
    g.CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 4, pre);
    VkImageSubresourceRange rng = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkClearColorValue cc; memset(&cc, 0, sizeof(cc));
    cc.float32[0] = 0.25f; cc.float32[1] = 0.5f; cc.float32[2] = 0.75f; cc.float32[3] = 1.0f;
    g.CmdClearColorImage(cmd, g.color.img, VK_IMAGE_LAYOUT_GENERAL, &cc, 1, &rng);
    memset(&cc, 0, sizeof(cc));
    g.CmdClearColorImage(cmd, g.mv.img, VK_IMAGE_LAYOUT_GENERAL, &cc, 1, &rng);
    g.CmdClearColorImage(cmd, g.out.img, VK_IMAGE_LAYOUT_GENERAL, &cc, 1, &rng);
    cc.float32[0] = 0.5f;
    g.CmdClearColorImage(cmd, g.depth.img, VK_IMAGE_LAYOUT_GENERAL, &cc, 1, &rng);
    VkMemoryBarrier mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    mb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
    g.CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &mb, 0, nullptr, 0, nullptr);

    NVSDK_NGX_Resource_VK rColor = NVSDK_NGX_Create_ImageView_Resource_VK(g.color.view, g.color.img, rng, g.color.fmt, kInW, kInH, false);
    NVSDK_NGX_Resource_VK rMv = NVSDK_NGX_Create_ImageView_Resource_VK(g.mv.view, g.mv.img, rng, g.mv.fmt, kInW, kInH, false);
    NVSDK_NGX_Resource_VK rDepth = NVSDK_NGX_Create_ImageView_Resource_VK(g.depth.view, g.depth.img, rng, g.depth.fmt, kInW, kInH, false);
    NVSDK_NGX_Resource_VK rOut = NVSDK_NGX_Create_ImageView_Resource_VK(g.out.view, g.out.img, rng, g.out.fmt, kOutW, kOutH, true);
    NVSDK_NGX_VK_DLSS_Eval_Params ep;
    memset(&ep, 0, sizeof(ep));
    ep.Feature.pInColor = &rColor;
    ep.Feature.pInOutput = &rOut;
    ep.pInDepth = &rDepth;
    ep.pInMotionVectors = &rMv;
    ep.InRenderSubrectDimensions.Width = kInW;
    ep.InRenderSubrectDimensions.Height = kInH;
    ep.InReset = 1;
    ep.InMVScaleX = 1.0f;
    ep.InMVScaleY = 1.0f;
    ep.InPreExposure = 1.0f;
    ep.InExposureScale = 1.0f;
    NVSDK_NGX_Result r = NGX_VULKAN_EVALUATE_DLSS_EXT(cmd, g.dlss, g.params, &ep);
    fprintf(stderr, "[nvg_ngx_probe] EvaluateFeature(DLSS) -> 0x%08x\n", (unsigned)r);
    if (NVSDK_NGX_FAILED(r)) return (int)r;

    VkMemoryBarrier mb2 = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mb2.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
    mb2.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    g.CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &mb2, 0, nullptr, 0, nullptr);
    VkBufferImageCopy bic; memset(&bic, 0, sizeof(bic));
    bic.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    bic.imageExtent = {kOutW, kOutH, 1};
    g.CmdCopyImageToBuffer(cmd, g.out.img, VK_IMAGE_LAYOUT_GENERAL, g.rb, 1, &bic);
    VkMemoryBarrier mb3 = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mb3.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    mb3.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    g.CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb3, 0, nullptr, 0, nullptr);
    g.evalRecorded = true;
    return (int)r;
}

static float half2float(uint16_t h) {
    uint32_t s = (h >> 15) & 1, e = (h >> 10) & 0x1f, m = h & 0x3ff, f;
    if (e == 0) { if (m == 0) f = s << 31; else { e = 127 - 15 + 1; while (!(m & 0x400)) { m <<= 1; --e; } m &= 0x3ff; f = (s << 31) | (e << 23) | (m << 13); } }
    else if (e == 31) f = (s << 31) | 0x7f800000 | (m << 13);
    else f = (s << 31) | ((e + 127 - 15) << 23) | (m << 13);
    float out; memcpy(&out, &f, 4); return out;
}

API int nvg_ngx_probe_dlss_eval_result(float rgba_center[4], unsigned *nonzero_pixels) {
    if (!g.evalRecorded || !g.rbMem) return -1;
    void *p = nullptr;
    if (g.MapMemory(g.dev, g.rbMem, 0, g.rbSize, 0, &p) != VK_SUCCESS || !p) return -2;
    const uint16_t *px = (const uint16_t *)p;
    unsigned nz = 0;
    for (size_t i = 0; i < (size_t)kOutW * kOutH; ++i)
        if (px[i * 4] | px[i * 4 + 1] | px[i * 4 + 2]) ++nz;
    size_t c = ((size_t)(kOutH / 2) * kOutW + kOutW / 2) * 4;
    if (rgba_center) for (int k = 0; k < 4; ++k) rgba_center[k] = half2float(px[c + k]);
    if (nonzero_pixels) *nonzero_pixels = nz;
    g.UnmapMemory(g.dev, g.rbMem);
    fprintf(stderr, "[nvg_ngx_probe] salida DLSS: %u/%u píxeles no nulos, centro=(%f,%f,%f,%f)\n", nz,
            kOutW * kOutH, half2float(px[c]), half2float(px[c + 1]), half2float(px[c + 2]), half2float(px[c + 3]));
    return 0;
}

API int nvg_ngx_probe_dlss_release(void) {
    NVSDK_NGX_Result r = NVSDK_NGX_Result_Success;
    if (g.dlss) {
        r = NVSDK_NGX_VULKAN_ReleaseFeature(g.dlss);
        fprintf(stderr, "[nvg_ngx_probe] ReleaseFeature -> 0x%08x\n", (unsigned)r);
        g.dlss = nullptr;
    }
    freeEvalResources();
    return (int)r;
}

API int nvg_ngx_probe_shutdown(void) {
    nvg_ngx_probe_dlss_release();
    if (g.caps) { NVSDK_NGX_VULKAN_DestroyParameters(g.caps); g.caps = nullptr; }
    if (g.params) { NVSDK_NGX_VULKAN_DestroyParameters(g.params); g.params = nullptr; }
    NVSDK_NGX_Result r = NVSDK_NGX_Result_Success;
    if (g.inited) {
        r = NVSDK_NGX_VULKAN_Shutdown1(g.dev);
        fprintf(stderr, "[nvg_ngx_probe] Shutdown1 -> 0x%08x\n", (unsigned)r);
        g.inited = false;
    }
    return (int)r;
}

API const char *nvg_ngx_probe_sdk_version(void) { return "NVIDIA DLSS SDK v310.9.16 (NVSDK_NGX_Version_API)"; }

// Extensiones que NGX pide (llamar ANTES de crear la VkInstance/VkDevice). Usa la API
// NVSDK_NGX_VULKAN_RequiredExtensions (marcada deprecated en el SDK, pero sin GPU ni init).
API int nvg_ngx_probe_required_extensions(unsigned *n_inst, const char ***inst_exts,
                                          unsigned *n_dev, const char ***dev_exts) {
    NVSDK_NGX_Result r = NVSDK_NGX_VULKAN_RequiredExtensions(n_inst, inst_exts, n_dev, dev_exts);
    fprintf(stderr, "[nvg_ngx_probe] RequiredExtensions -> 0x%08x\n", (unsigned)r);
    return (int)r;
}
