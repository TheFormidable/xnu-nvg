// nvg_ngx_probe v2: sonda de NGX/DLSS (Vulkan) para xnu-nvg.
// Enlaza estáticamente libnvsdk_ngx.a del DLSS SDK 310.9.16 (NVIDIA/DLSS, tag v310.9.16).
// No usa libvulkan ni libm: todas las funciones Vulkan se obtienen con los proc addr que pasa la app.
//
// API C exportada en nvg_ngx_probe.h. La v2 mantiene intactas las funciones de la v1 y añade:
// DLSS SR con patrón no uniforme y estadísticas frente a una bilineal en CPU, create2 (DLAA y modos),
// ajustes óptimos, Ray Reconstruction (DLSS-D) y Frame Generation / MFG (DLSS-G), con timestamps de GPU.
// NVG_NGX_LOG=0/1/2 fija el nivel de log de NGX (por defecto 1). Todos los mensajes son ASCII.
// NVG_NGX_PROFILE=1: una linea "PROFILE" por eval con los microsegundos de CPU de cada paso (liberar, crear imagenes y
// memoria, patron, subida, grabar NGX y readback) y el total de vkAllocateMemory/vkFreeMemory/map/unmap.
// nvg_ngx_probe_set_reuse(1): los evals sin reset de SR, RR y FG reutilizan las imagenes, la memoria y las entradas
// del eval anterior y solo graban el evaluate y el readback (modo sustain de rt_probe; K1 arranque 12: recrearlo todo
// en cada eval dejaba la GPU al ~25 % y el DVFS en P5).

#define VK_NO_PROTOTYPES 1
#include <vulkan/vulkan.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <wchar.h>
#include <time.h>
#include <unistd.h>
#include <sys/syscall.h>
#include <string>
#include <vector>
#include <new>
#include <pthread.h>

#include "nvsdk_ngx.h"
#include "nvsdk_ngx_vk.h"
#include "nvsdk_ngx_helpers.h"
#include "nvsdk_ngx_helpers_vk.h"
#include "nvsdk_ngx_helpers_dlssd_vk.h"
#include "nvsdk_ngx_defs_dlssg.h"

#include "nvg_ngx_probe.h"

#define API extern "C" __attribute__((visibility("default")))

namespace {

const char *kProjectId = "5d3c6f0e-6a4b-4e43-9c7b-0b8f1e2a9c11";

struct Img {
    VkImage img = VK_NULL_HANDLE; VkDeviceMemory mem = VK_NULL_HANDLE; VkImageView view = VK_NULL_HANDLE;
    VkFormat fmt = VK_FORMAT_UNDEFINED; uint32_t w = 0, h = 0;
};
struct Buf { VkBuffer buf = VK_NULL_HANDLE; VkDeviceMemory mem = VK_NULL_HANDLE; VkDeviceSize size = 0; };

enum Kind { K_SR = 0, K_RR = 1, K_FG = 2, K_COUNT = 3 };

// Estado de un feature (SR, RR o FG) y de su último eval.
struct Run {
    NVSDK_NGX_Handle *h = nullptr;
    NVSDK_NGX_Parameter *params = nullptr;
    unsigned inW = 0, inH = 0, outW = 0, outH = 0;
    int pq = 0, flags = 0;
    VkFormat outFmt = VK_FORMAT_R16G16B16A16_SFLOAT;
    // recursos del último eval
    std::vector<Img> imgs;      // entradas
    std::vector<Buf> staging;   // buffers de subida
    Img out; Buf rb;
    bool recorded = false;
    // referencia
    unsigned pattern = 0;
    bool ana = false; float scale = 1.f;   // v4: escena analítica (H1/H2)
    std::vector<float> inPix;   // patrón de entrada cuantizado (RGBA) para la bilineal (SR/RR)
    int prevShift = 0, curShift = 0; unsigned mfc = 1, mfi = 1;
    // timestamps
    VkQueryPool qp = VK_NULL_HANDLE; bool ts = false;
    uint64_t fgFrameId = 0;
    // reuse (FG): backbuffers ya subidos, por desplazamiento modulo 64 (el patron de FG es periodico de 64 px)
    struct FgStage { bool ok = false; int key = 0; Buf b; } fgStage[4];
};

struct ProbeState {
    VkInstance inst = VK_NULL_HANDLE;
    VkPhysicalDevice pd = VK_NULL_HANDLE;
    VkDevice dev = VK_NULL_HANDLE;
    PFN_vkGetInstanceProcAddr gipa = nullptr;
    PFN_vkGetDeviceProcAddr gdpa = nullptr;
    bool inited = false;
    NVSDK_NGX_Parameter *caps = nullptr;
    std::wstring appDataW, snippetW;
    const wchar_t *pathList[1] = {nullptr};
    NVSDK_NGX_FeatureCommonInfo fci;
    uint32_t queueFamily = 0;
    float tsPeriod = 0.f; uint32_t tsBits = 0; bool tsQueried = false;
    Run run[K_COUNT];
    bool reuse = false;   // nvg_ngx_probe_set_reuse
    int profile = -1;     // NVG_NGX_PROFILE, leido una vez
    // NVG_NGX_PROFILE: llamadas y microsegundos de memoria Vulkan del eval en curso
    unsigned pAllocN = 0, pFreeN = 0, pMapN = 0, pUnmapN = 0;
    uint64_t pAllocUs = 0, pFreeUs = 0, pMapUs = 0, pUnmapUs = 0, pCopyUs = 0;

    PFN_vkGetPhysicalDeviceMemoryProperties GetPhysicalDeviceMemoryProperties = nullptr;
    PFN_vkGetPhysicalDeviceProperties GetPhysicalDeviceProperties = nullptr;
    PFN_vkGetPhysicalDeviceQueueFamilyProperties GetPhysicalDeviceQueueFamilyProperties = nullptr;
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
    PFN_vkCmdCopyBufferToImage CmdCopyBufferToImage = nullptr;
    PFN_vkCreateQueryPool CreateQueryPool = nullptr;
    PFN_vkDestroyQueryPool DestroyQueryPool = nullptr;
    PFN_vkCmdResetQueryPool CmdResetQueryPool = nullptr;
    PFN_vkCmdWriteTimestamp CmdWriteTimestamp = nullptr;
    PFN_vkGetQueryPoolResults GetQueryPoolResults = nullptr;
};

ProbeState g;

// ---- NVG_NGX_PROFILE ----
bool profileOn() {
    if (g.profile < 0) { const char *e = getenv("NVG_NGX_PROFILE"); g.profile = e && e[0] == '1' && !e[1] ? 1 : 0; }
    return g.profile == 1;
}

// Reloj monotono por syscall (ya importada): sin imports nuevos de glibc.
uint64_t nowUs() {
    struct timespec ts = {0, 0};
    if (syscall(SYS_clock_gettime, CLOCK_MONOTONIC, &ts)) return 0;
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}

// Un eval: marcas de paso (us desde la marca anterior) y, al final, los totales de memoria Vulkan del eval.
struct Prof {
    bool on; uint64_t t0 = 0, last = 0; std::string s;
    Prof() : on(profileOn()) {
        if (!on) return;
        t0 = last = nowUs();
        g.pAllocN = g.pFreeN = g.pMapN = g.pUnmapN = 0;
        g.pAllocUs = g.pFreeUs = g.pMapUs = g.pUnmapUs = g.pCopyUs = 0;
    }
    void mark(const char *step) {
        if (!on) return;
        uint64_t t = nowUs();
        char b[64]; sprintf(b, " %.24s=%llu", step, (unsigned long long)(t - last));   // sprintf: ya importada
        s += b; last = t;
    }
    void done(const char *kind, bool reused) {
        if (!on) return;
        fprintf(stderr, "[nvg_ngx_probe] PROFILE %s reuse=%d%s total=%llu alloc=%u/%llu free=%u/%llu map=%u/%llu "
                "unmap=%u/%llu copy=%llu us\n", kind, reused ? 1 : 0, s.c_str(), (unsigned long long)(nowUs() - t0),
                g.pAllocN, (unsigned long long)g.pAllocUs, g.pFreeN, (unsigned long long)g.pFreeUs, g.pMapN,
                (unsigned long long)g.pMapUs, g.pUnmapN, (unsigned long long)g.pUnmapUs, (unsigned long long)g.pCopyUs);
    }
};

// vkAllocateMemory/vkFreeMemory/vkMapMemory/vkUnmapMemory contados y medidos con NVG_NGX_PROFILE=1.
VkResult allocMem(const VkMemoryAllocateInfo *ai, VkDeviceMemory *mem) {
    if (!profileOn()) return g.AllocateMemory(g.dev, ai, nullptr, mem);
    uint64_t t = nowUs();
    VkResult r = g.AllocateMemory(g.dev, ai, nullptr, mem);
    g.pAllocUs += nowUs() - t; ++g.pAllocN;
    return r;
}
void freeMem(VkDeviceMemory mem) {
    if (!profileOn()) { g.FreeMemory(g.dev, mem, nullptr); return; }
    uint64_t t = nowUs();
    g.FreeMemory(g.dev, mem, nullptr);
    g.pFreeUs += nowUs() - t; ++g.pFreeN;
}
VkResult mapMem(VkDeviceMemory mem, VkDeviceSize size, void **p) {
    if (!profileOn()) return g.MapMemory(g.dev, mem, 0, size, 0, p);
    uint64_t t = nowUs();
    VkResult r = g.MapMemory(g.dev, mem, 0, size, 0, p);
    g.pMapUs += nowUs() - t; ++g.pMapN;
    return r;
}
void unmapMem(VkDeviceMemory mem) {
    if (!profileOn()) { g.UnmapMemory(g.dev, mem); return; }
    uint64_t t = nowUs();
    g.UnmapMemory(g.dev, mem);
    g.pUnmapUs += nowUs() - t; ++g.pUnmapN;
}
void copyToMapped(void *dst, const void *src, size_t n) {
    if (!profileOn()) { memcpy(dst, src, n); return; }
    uint64_t t = nowUs();
    memcpy(dst, src, n);
    g.pCopyUs += nowUs() - t;
}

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

void fillCommonInfo(NVSDK_NGX_FeatureCommonInfo &fci, const wchar_t **pathList, const std::wstring &snippetW) {
    memset(&fci, 0, sizeof(fci));
    if (!snippetW.empty()) {
        pathList[0] = snippetW.c_str();
        fci.PathListInfo.Path = pathList;
        fci.PathListInfo.Length = 1;
    }
    fci.LoggingInfo.LoggingCallback = logCb;
    fci.LoggingInfo.MinimumLoggingLevel = (NVSDK_NGX_Logging_Level)logLevelFromEnv();
    fci.LoggingInfo.DisableOtherLoggingSinks = false;
}

bool loadVk() {
#define LI(n) g.n = (PFN_vk##n)g.gipa(g.inst, "vk" #n); if (!g.n) { fprintf(stderr, "[nvg_ngx_probe] missing vk" #n "\n"); return false; }
#define LD(n) g.n = (PFN_vk##n)g.gdpa(g.dev, "vk" #n); if (!g.n) { fprintf(stderr, "[nvg_ngx_probe] missing vk" #n "\n"); return false; }
    LI(GetPhysicalDeviceMemoryProperties) LI(GetPhysicalDeviceProperties) LI(GetPhysicalDeviceQueueFamilyProperties)
    LD(CreateImage) LD(DestroyImage) LD(GetImageMemoryRequirements) LD(AllocateMemory) LD(FreeMemory)
    LD(BindImageMemory) LD(CreateImageView) LD(DestroyImageView) LD(CreateBuffer) LD(DestroyBuffer)
    LD(GetBufferMemoryRequirements) LD(BindBufferMemory) LD(MapMemory) LD(UnmapMemory)
    LD(CmdPipelineBarrier) LD(CmdClearColorImage) LD(CmdCopyImageToBuffer) LD(CmdCopyBufferToImage)
    LD(CreateQueryPool) LD(DestroyQueryPool) LD(CmdResetQueryPool) LD(CmdWriteTimestamp) LD(GetQueryPoolResults)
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

VkResult makeImage(Img &im, VkFormat fmt, uint32_t w, uint32_t h) {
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
    r = allocMem(&ai, &im.mem);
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

VkResult makeHostBuffer(Buf &b, VkDeviceSize size, VkBufferUsageFlags usage) {
    b.size = size;
    VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = size;
    bi.usage = usage;
    bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VkResult r = g.CreateBuffer(g.dev, &bi, nullptr, &b.buf);
    if (r != VK_SUCCESS) return r;
    VkMemoryRequirements mr;
    g.GetBufferMemoryRequirements(g.dev, b.buf, &mr);
    int mt = findMemType(mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (mt < 0) return VK_ERROR_OUT_OF_HOST_MEMORY;
    VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = mr.size;
    ai.memoryTypeIndex = (uint32_t)mt;
    r = allocMem(&ai, &b.mem);
    if (r != VK_SUCCESS) return r;
    return g.BindBufferMemory(g.dev, b.buf, b.mem, 0);
}

void freeImage(Img &im) {
    if (im.view) g.DestroyImageView(g.dev, im.view, nullptr);
    if (im.img) g.DestroyImage(g.dev, im.img, nullptr);
    if (im.mem) freeMem(im.mem);
    im = Img();
}

void freeBuf(Buf &b) {
    if (b.buf) g.DestroyBuffer(g.dev, b.buf, nullptr);
    if (b.mem) freeMem(b.mem);
    b = Buf();
}

void freeRunResources(Run &r) {
    if (!g.dev || !g.DestroyImage) return;
    for (auto &im : r.imgs) freeImage(im);
    r.imgs.clear();
    for (auto &b : r.staging) freeBuf(b);
    r.staging.clear();
    freeImage(r.out);
    freeBuf(r.rb);
    for (auto &fs : r.fgStage) { freeBuf(fs.b); fs.ok = false; }
    r.recorded = false;
}

// Reuso: el eval anterior de este feature ya se envio y se espero; esto solo ordena su readback y las escrituras de NGX
// antes del siguiente evaluate sobre las mismas imagenes.
void recordReuseBarrier(VkCommandBuffer cmd) {
    VkMemoryBarrier mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mb.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT |
                       VK_ACCESS_SHADER_WRITE_BIT;
    mb.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
    g.CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &mb, 0, nullptr,
                         0, nullptr);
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

// ---- half / formatos ----
float half2float(uint16_t h) {
    uint32_t s = (h >> 15) & 1, e = (h >> 10) & 0x1f, m = h & 0x3ff, f;
    if (e == 0) { if (m == 0) f = s << 31; else { e = 127 - 15 + 1; while (!(m & 0x400)) { m <<= 1; --e; } m &= 0x3ff; f = (s << 31) | (e << 23) | (m << 13); } }
    else if (e == 31) f = (s << 31) | 0x7f800000 | (m << 13);
    else f = (s << 31) | ((e + 127 - 15) << 23) | (m << 13);
    float out; memcpy(&out, &f, 4); return out;
}

uint16_t float2half(float v) {  // redondeo al par más cercano
    uint32_t x; memcpy(&x, &v, 4);
    uint32_t s = (x >> 16) & 0x8000;
    int32_t e = (int32_t)((x >> 23) & 0xff) - 127 + 15;
    uint32_t m = x & 0x7fffff;
    if (((x >> 23) & 0xff) == 0xff) return (uint16_t)(s | 0x7c00 | (m ? 0x200 : 0));
    if (e >= 31) return (uint16_t)(s | 0x7c00);
    if (e <= 0) {
        if (e < -10) return (uint16_t)s;
        m |= 0x800000;
        uint32_t sh = (uint32_t)(14 - e);
        uint32_t hm = m >> sh, rem = m & ((1u << sh) - 1), half = 1u << (sh - 1);
        if (rem > half || (rem == half && (hm & 1))) ++hm;
        return (uint16_t)(s | hm);
    }
    uint32_t hm = m >> 13, rem = m & 0x1fff;
    uint32_t r = s | ((uint32_t)e << 10) | hm;
    if (rem > 0x1000 || (rem == 0x1000 && (hm & 1))) ++r;
    return (uint16_t)r;
}

uint32_t fmtBytes(VkFormat f) {
    switch (f) {
    case VK_FORMAT_R16G16B16A16_SFLOAT: return 8;
    case VK_FORMAT_R8G8B8A8_UNORM: return 4;
    case VK_FORMAT_R16G16_SFLOAT: return 4;
    case VK_FORMAT_R32_SFLOAT: return 4;
    case VK_FORMAT_R16_SFLOAT: return 2;
    default: return 0;
    }
}

uint8_t unorm8(float v) { if (!(v > 0.f)) return 0; if (v >= 1.f) return 255; return (uint8_t)(v * 255.f + 0.5f); }

void packPixel(VkFormat f, const float v[4], uint8_t *d) {
    switch (f) {
    case VK_FORMAT_R16G16B16A16_SFLOAT: { uint16_t h[4]; for (int k = 0; k < 4; ++k) h[k] = float2half(v[k]); memcpy(d, h, 8); break; }
    case VK_FORMAT_R8G8B8A8_UNORM: for (int k = 0; k < 4; ++k) d[k] = unorm8(v[k]); break;
    case VK_FORMAT_R16G16_SFLOAT: { uint16_t h[2] = {float2half(v[0]), float2half(v[1])}; memcpy(d, h, 4); break; }
    case VK_FORMAT_R32_SFLOAT: memcpy(d, &v[0], 4); break;
    case VK_FORMAT_R16_SFLOAT: { uint16_t h = float2half(v[0]); memcpy(d, &h, 2); break; }
    default: break;
    }
}

void unpackPixel(VkFormat f, const uint8_t *d, float o[4]) {
    o[0] = o[1] = o[2] = 0.f; o[3] = 1.f;
    switch (f) {
    case VK_FORMAT_R16G16B16A16_SFLOAT: { uint16_t h[4]; memcpy(h, d, 8); for (int k = 0; k < 4; ++k) o[k] = half2float(h[k]); break; }
    case VK_FORMAT_R8G8B8A8_UNORM: for (int k = 0; k < 4; ++k) o[k] = d[k] / 255.f; break;
    default: break;
    }
}

// Cuantiza un valor RGBA como lo almacenaría el formato.
void quantize(VkFormat f, float v[4]) { uint8_t tmp[16]; packPixel(f, v, tmp); float o[4]; unpackPixel(f, tmp, o); for (int k = 0; k < 4; ++k) v[k] = o[k]; }

bool finite(float v) { uint32_t x; memcpy(&x, &v, 4); return ((x >> 23) & 0xff) != 0xff; }

// ---- patrones ----
void patFlat(float o[4]) { o[0] = 0.25f; o[1] = 0.5f; o[2] = 0.75f; o[3] = 1.f; }

void patGradChecker(uint32_t x, uint32_t y, uint32_t w, uint32_t h, float o[4]) {
    o[0] = w > 1 ? (float)x / (float)(w - 1) : 0.f;
    o[1] = h > 1 ? (float)y / (float)(h - 1) : 0.f;
    o[2] = (((x >> 4) + (y >> 4)) & 1) ? 0.8f : 0.2f;
    o[3] = 1.f;
}

// v4: escena analítica en coordenadas normalizadas (u, v) de la salida
void patScene(float u, float v, uint32_t outW, uint32_t outH, float scale, float o[4]) {
    const float tau = 6.28318530718f;
    o[0] = (0.5f + 0.4f * sinf(tau * u * (float)outW / 5.f)) * scale;
    o[1] = (0.5f + 0.4f * sinf(tau * v * (float)outH / 5.f)) * scale;
    float t = 24.f * u + 13.5f * v; t -= floorf(t);
    o[2] = (t < 0.5f ? 0.8f : 0.2f) * scale;
    o[3] = 1.f;
}

// Patrón periódico (64 px en x) para FG, evaluado en una x real ya desplazada.
void patPeriodic(float xs, uint32_t y, uint32_t h, float o[4]) {
    float xm = xs - 64.f * (float)(long long)(xs / 64.f);
    if (xm < 0.f) xm += 64.f;
    if (xm >= 64.f) xm -= 64.f;
    float t = xm / 64.f;                       // 0..1
    float tri = t < 0.5f ? 2.f * t : 2.f - 2.f * t;
    o[0] = 0.1f + 0.8f * tri;
    o[1] = h > 1 ? (float)y / (float)(h - 1) : 0.f;
    int cx = xm >= 32.f ? 1 : 0;
    o[2] = ((cx + (int)(y >> 5)) & 1) ? 0.8f : 0.2f;
    o[3] = 1.f;
}

// ---- timestamps ----
void queryTimestampSupport() {
    if (g.tsQueried) return;
    g.tsQueried = true;
    VkPhysicalDeviceProperties p;
    g.GetPhysicalDeviceProperties(g.pd, &p);
    g.tsPeriod = p.limits.timestampPeriod;
    uint32_t n = 0;
    g.GetPhysicalDeviceQueueFamilyProperties(g.pd, &n, nullptr);
    std::vector<VkQueueFamilyProperties> qf(n);
    if (n) g.GetPhysicalDeviceQueueFamilyProperties(g.pd, &n, qf.data());
    g.tsBits = g.queueFamily < n ? qf[g.queueFamily].timestampValidBits : 0;
    fprintf(stderr, "[nvg_ngx_probe] timestamps: family %u validBits %u period %.3f ns\n", g.queueFamily, g.tsBits, g.tsPeriod);
}

void tsBegin(Run &r, VkCommandBuffer cmd) {
    queryTimestampSupport();
    r.ts = false;
    if (!g.tsBits || g.tsPeriod <= 0.f) return;
    if (!r.qp) {
        VkQueryPoolCreateInfo qi = {VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
        qi.queryCount = 2;
        if (g.CreateQueryPool(g.dev, &qi, nullptr, &r.qp) != VK_SUCCESS) { r.qp = VK_NULL_HANDLE; return; }
    }
    g.CmdResetQueryPool(cmd, r.qp, 0, 2);
    g.CmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, r.qp, 0);
    r.ts = true;
}

void tsEnd(Run &r, VkCommandBuffer cmd) {
    if (r.ts) g.CmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, r.qp, 1);
}

float tsRead(Run &r) {
    if (!r.ts || !r.qp) return -1.f;
    uint64_t t[2] = {0, 0};
    if (g.GetQueryPoolResults(g.dev, r.qp, 0, 2, sizeof(t), t, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) != VK_SUCCESS)
        return -1.f;
    uint64_t mask = g.tsBits >= 64 ? ~0ull : ((1ull << g.tsBits) - 1);
    uint64_t d = (t[1] - t[0]) & mask;
    return (float)((double)d * (double)g.tsPeriod / 1.0e6);
}

// ---- grabación común ----
// Crea una imagen de entrada; si data no es nula se subirá con staging, si no se limpiará a clear.
struct InputSpec { Img *img; const std::vector<uint8_t> *data; float clear[4]; };

bool recordInputs(VkCommandBuffer cmd, Run &r, std::vector<InputSpec> &specs) {
    std::vector<VkImageMemoryBarrier> pre;
    for (auto &s : specs) pre.push_back(barrier(s.img->img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT));
    pre.push_back(barrier(r.out.img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT));
    g.CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr,
                         (uint32_t)pre.size(), pre.data());
    VkImageSubresourceRange rng = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    for (auto &s : specs) {
        if (s.data) {
            Buf b;
            if (makeHostBuffer(b, s.data->size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT) != VK_SUCCESS) { freeBuf(b); return false; }
            void *p = nullptr;
            if (mapMem(b.mem, b.size, &p) != VK_SUCCESS || !p) { freeBuf(b); return false; }
            copyToMapped(p, s.data->data(), s.data->size());
            unmapMem(b.mem);
            r.staging.push_back(b);
            VkBufferImageCopy bic; memset(&bic, 0, sizeof(bic));
            bic.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            bic.imageExtent = {s.img->w, s.img->h, 1};
            g.CmdCopyBufferToImage(cmd, b.buf, s.img->img, VK_IMAGE_LAYOUT_GENERAL, 1, &bic);
        } else {
            VkClearColorValue cc; memset(&cc, 0, sizeof(cc));
            for (int k = 0; k < 4; ++k) cc.float32[k] = s.clear[k];
            g.CmdClearColorImage(cmd, s.img->img, VK_IMAGE_LAYOUT_GENERAL, &cc, 1, &rng);
        }
    }
    VkClearColorValue zero; memset(&zero, 0, sizeof(zero));
    g.CmdClearColorImage(cmd, r.out.img, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &rng);
    VkMemoryBarrier mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    mb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
    g.CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &mb, 0, nullptr, 0, nullptr);
    return true;
}

bool makeReadback(Run &r) {
    return makeHostBuffer(r.rb, (VkDeviceSize)r.out.w * r.out.h * fmtBytes(r.out.fmt), VK_BUFFER_USAGE_TRANSFER_DST_BIT) == VK_SUCCESS;
}

void recordReadback(VkCommandBuffer cmd, Run &r) {
    VkMemoryBarrier mb2 = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mb2.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
    mb2.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    g.CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &mb2, 0, nullptr, 0, nullptr);
    VkBufferImageCopy bic; memset(&bic, 0, sizeof(bic));
    bic.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    bic.imageExtent = {r.out.w, r.out.h, 1};
    g.CmdCopyImageToBuffer(cmd, r.out.img, VK_IMAGE_LAYOUT_GENERAL, r.rb.buf, 1, &bic);
    VkMemoryBarrier mb3 = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mb3.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    mb3.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    g.CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb3, 0, nullptr, 0, nullptr);
    r.recorded = true;
}

// Rellena un buffer de subida con el patrón (y guarda la versión cuantizada para la referencia).
void buildPattern(Run &r, unsigned pattern, const Img &img, std::vector<uint8_t> &bytes) {
    uint32_t bpp = fmtBytes(img.fmt);
    bytes.assign((size_t)img.w * img.h * bpp, 0);
    r.inPix.assign((size_t)img.w * img.h * 4, 0.f);
    for (uint32_t y = 0; y < img.h; ++y)
        for (uint32_t x = 0; x < img.w; ++x) {
            float v[4];
            if (pattern == NVG_NGX_PATTERN_GRADIENT_CHECKER) patGradChecker(x, y, img.w, img.h, v); else patFlat(v);
            size_t i = (size_t)y * img.w + x;
            packPixel(img.fmt, v, &bytes[i * bpp]);
            quantize(img.fmt, v);
            memcpy(&r.inPix[i * 4], v, sizeof(v));
        }
}

void bilinearRef(const Run &r, uint32_t ox, uint32_t oy, float o[4]) {
    float sx = ((float)ox + 0.5f) * (float)r.inW / (float)r.outW - 0.5f;
    float sy = ((float)oy + 0.5f) * (float)r.inH / (float)r.outH - 0.5f;
    if (sx < 0.f) sx = 0.f;
    if (sy < 0.f) sy = 0.f;
    if (sx > (float)(r.inW - 1)) sx = (float)(r.inW - 1);
    if (sy > (float)(r.inH - 1)) sy = (float)(r.inH - 1);
    uint32_t x0 = (uint32_t)sx, y0 = (uint32_t)sy;
    uint32_t x1 = x0 + 1 < r.inW ? x0 + 1 : x0, y1 = y0 + 1 < r.inH ? y0 + 1 : y0;
    float fx = sx - (float)x0, fy = sy - (float)y0;
    const float *p00 = &r.inPix[((size_t)y0 * r.inW + x0) * 4], *p10 = &r.inPix[((size_t)y0 * r.inW + x1) * 4];
    const float *p01 = &r.inPix[((size_t)y1 * r.inW + x0) * 4], *p11 = &r.inPix[((size_t)y1 * r.inW + x1) * 4];
    for (int k = 0; k < 4; ++k)
        o[k] = (p00[k] * (1.f - fx) + p10[k] * fx) * (1.f - fy) + (p01[k] * (1.f - fx) + p11[k] * fx) * fy;
}

float absf(float v) { return v < 0.f ? -v : v; }

// Calcula estadísticas sobre la salida leída. kind decide la referencia.
int computeStats(Kind kind, Run &r, nvg_ngx_probe_stats *st) {
    if (!r.recorded || !r.rb.mem || !st) return -1;
    memset(st, 0, sizeof(*st));
    void *p = nullptr;
    if (g.MapMemory(g.dev, r.rb.mem, 0, r.rb.size, 0, &p) != VK_SUCCESS || !p) return -2;
    const uint8_t *px = (const uint8_t *)p;
    uint32_t w = r.out.w, h = r.out.h, bpp = fmtBytes(r.out.fmt);
    st->width = w; st->height = h;
    float fgShift = 0.f; uint32_t margin = 0;
    if (kind == K_FG) {
        fgShift = (float)r.prevShift + (float)(r.curShift - r.prevShift) * (float)r.mfi / (float)(r.mfc + 1);
        int d = r.curShift - r.prevShift; if (d < 0) d = -d;
        margin = (uint32_t)d + 8;
        st->ref_shift_px = fgShift;
    }
    double sumErr[3] = {0, 0, 0}, sumOut[3] = {0, 0, 0}, sumRef[3] = {0, 0, 0};
    float maxErr = 0.f; uint32_t mx = 0, my = 0, cmp = 0, wr = 0, nf = 0;
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x) {
            float o[4], ref[4];
            unpackPixel(r.out.fmt, px + ((size_t)y * w + x) * bpp, o);
            if (!finite(o[0]) || !finite(o[1]) || !finite(o[2]) || !finite(o[3])) { ++nf; continue; }
            if (o[0] != 0.f || o[1] != 0.f || o[2] != 0.f) ++wr;
            if (r.ana && kind != K_FG) {
                if (x < 8 || y < 8 || x + 8 >= w || y + 8 >= h) continue;
                patScene(((float)x + 0.5f) / (float)w, ((float)y + 0.5f) / (float)h, w, h, r.scale, ref);
                quantize(r.out.fmt, ref);
            } else if (kind == K_FG) {
                if (x < margin || x + margin >= w) continue;
                patPeriodic((float)x - fgShift, y, h, ref);
                quantize(r.out.fmt, ref);
            } else {
                bilinearRef(r, x, y, ref);
            }
            ++cmp;
            for (int k = 0; k < 3; ++k) {
                float e = absf(o[k] - ref[k]);
                sumErr[k] += e; sumOut[k] += o[k]; sumRef[k] += ref[k];
                if (e > maxErr) { maxErr = e; mx = x; my = y; }
            }
        }
    st->compared_pixels = cmp; st->written_pixels = wr; st->nonfinite_pixels = nf;
    double all = 0;
    for (int k = 0; k < 3; ++k) {
        st->mean_abs_err_rgb[k] = cmp ? (float)(sumErr[k] / cmp) : 0.f;
        st->out_mean[k] = cmp ? (float)(sumOut[k] / cmp) : 0.f;
        st->ref_mean[k] = cmp ? (float)(sumRef[k] / cmp) : 0.f;
        all += sumErr[k];
    }
    st->mean_abs_err = cmp ? (float)(all / (3.0 * cmp)) : 0.f;
    st->max_abs_err = maxErr; st->max_err_x = mx; st->max_err_y = my;
    const uint32_t sxs[5] = {w / 2, w / 4, 3 * w / 4, w / 4, 3 * w / 4}, sys[5] = {h / 2, h / 4, h / 4, 3 * h / 4, 3 * h / 4};
    for (int i = 0; i < 5; ++i) {
        st->sample_x[i] = sxs[i]; st->sample_y[i] = sys[i];
        unpackPixel(r.out.fmt, px + ((size_t)sys[i] * w + sxs[i]) * bpp, st->sample_out[i]);
        if (kind == K_FG) { patPeriodic((float)sxs[i] - fgShift, sys[i], h, st->sample_ref[i]); quantize(r.out.fmt, st->sample_ref[i]); }
        else if (r.ana) patScene(((float)sxs[i] + 0.5f) / (float)w, ((float)sys[i] + 0.5f) / (float)h, w, h, r.scale, st->sample_ref[i]);
        else bilinearRef(r, sxs[i], sys[i], st->sample_ref[i]);
    }
    g.UnmapMemory(g.dev, r.rb.mem);
    st->gpu_ms = tsRead(r);
    static const char *names[K_COUNT] = {"DLSS SR", "DLSS RR", "DLSS FG"};
    fprintf(stderr, "[nvg_ngx_probe] %s stats: %ux%u compared=%u written=%u nonfinite=%u mean|err|=%.5f max|err|=%.5f at (%u,%u) "
            "out_mean=(%.4f,%.4f,%.4f) ref_mean=(%.4f,%.4f,%.4f) gpu=%.3f ms\n",
            names[kind], w, h, cmp, wr, nf, st->mean_abs_err, st->max_abs_err, mx, my,
            st->out_mean[0], st->out_mean[1], st->out_mean[2], st->ref_mean[0], st->ref_mean[1], st->ref_mean[2], st->gpu_ms);
    return 0;
}

bool ensureVk() { return g.CreateImage || loadVk(); }

NVSDK_NGX_Result ensureParams(Run &r) {
    if (r.params) return NVSDK_NGX_Result_Success;
    NVSDK_NGX_Result res = NVSDK_NGX_VULKAN_AllocateParameters(&r.params);
    if (NVSDK_NGX_FAILED(res)) r.params = nullptr;
    return res;
}

NVSDK_NGX_Result ensureCaps() {
    if (g.caps) return NVSDK_NGX_Result_Success;
    NVSDK_NGX_Result r = NVSDK_NGX_VULKAN_GetCapabilityParameters(&g.caps);
    fprintf(stderr, "[nvg_ngx_probe] GetCapabilityParameters -> 0x%08x\n", (unsigned)r);
    if (NVSDK_NGX_FAILED(r)) g.caps = nullptr;
    return r;
}

bool validDims(unsigned inW, unsigned inH, unsigned outW, unsigned outH, int pq) {
    if (!inW || !inH || !outW || !outH || inW > outW || inH > outH) return false;
    if (pq < NVSDK_NGX_PerfQuality_Value_MaxPerf || pq > NVSDK_NGX_PerfQuality_Value_DLAA) return false;
    if (pq == NVSDK_NGX_PerfQuality_Value_DLAA && (inW != outW || inH != outH)) return false;
    return true;
}

// Rellena la info de descubrimiento para consultas previas a init.
struct Discovery {
    std::wstring appW, snipW;
    const wchar_t *pathList[1] = {nullptr};
    NVSDK_NGX_FeatureCommonInfo fci;
    NVSDK_NGX_FeatureDiscoveryInfo di;
    Discovery(int feature, const char *app, const char *snip) {
        appW = widen(app ? app : ".");
        if (snip && *snip) snipW = widen(snip);
        fillCommonInfo(fci, pathList, snipW);
        memset(&di, 0, sizeof(di));
        di.SDKVersion = NVSDK_NGX_Version_API;
        di.FeatureID = (NVSDK_NGX_Feature)feature;
        di.Identifier.IdentifierType = NVSDK_NGX_Application_Identifier_Type_Project_Id;
        di.Identifier.v.ProjectDesc.ProjectId = kProjectId;
        di.Identifier.v.ProjectDesc.EngineType = NVSDK_NGX_ENGINE_TYPE_CUSTOM;
        di.Identifier.v.ProjectDesc.EngineVersion = "1.0";
        di.ApplicationDataPath = appW.c_str();
        di.FeatureInfo = &fci;
    }
};

const uint32_t kInW = 960, kInH = 540, kOutW = 1920, kOutH = 1080;

// Perspectiva 90 grados, fila mayor, multiplicación por la izquierda (v * M), near 0.1, far 1000.
void perspective(float aspect, float P[16], float Pinv[16]) {
    const float n = 0.1f, f = 1000.f, A = f / (f - n), B = -n * f / (f - n);
    memset(P, 0, 16 * sizeof(float)); memset(Pinv, 0, 16 * sizeof(float));
    P[0] = 1.f / aspect; P[5] = 1.f; P[10] = A; P[11] = 1.f; P[14] = B;
    Pinv[0] = aspect; Pinv[5] = 1.f; Pinv[11] = 1.f / B; Pinv[14] = 1.f; Pinv[15] = -A / B;
}

void identity(float M[16]) { memset(M, 0, 16 * sizeof(float)); M[0] = M[5] = M[10] = M[15] = 1.f; }

} // namespace

// =========================================================================================== v1

API int nvg_ngx_probe_init(VkInstance instance, VkPhysicalDevice pd, VkDevice device,
                           PFN_vkGetInstanceProcAddr gipa, PFN_vkGetDeviceProcAddr gdpa,
                           const char *app_data_dir, const char *snippet_dir) {
    if (g.inited) return NVSDK_NGX_Result_Success;
    g.inst = instance; g.pd = pd; g.dev = device; g.gipa = gipa; g.gdpa = gdpa;
    g.appDataW = widen(app_data_dir ? app_data_dir : ".");
    g.snippetW = (snippet_dir && *snippet_dir) ? widen(snippet_dir) : std::wstring();
    fillCommonInfo(g.fci, g.pathList, g.snippetW);
    NVSDK_NGX_Result r = NVSDK_NGX_VULKAN_Init_with_ProjectID(
        kProjectId, NVSDK_NGX_ENGINE_TYPE_CUSTOM, "1.0",
        g.appDataW.c_str(), instance, pd, device, gipa, gdpa, &g.fci, NVSDK_NGX_Version_API);
    fprintf(stderr, "[nvg_ngx_probe] NVSDK_NGX_VULKAN_Init_with_ProjectID -> 0x%08x\n", (unsigned)r);
    if (NVSDK_NGX_SUCCEED(r)) g.inited = true;
    return (int)r;
}

API int nvg_ngx_probe_dlss_caps(int *available, int *needs_update, unsigned *min_driver) {
    if (!g.inited) return (int)NVSDK_NGX_Result_FAIL_NotInitialized;
    NVSDK_NGX_Result r0 = ensureCaps();
    if (NVSDK_NGX_FAILED(r0)) return (int)r0;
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

static int srCreate(VkCommandBuffer cmd, unsigned inW, unsigned inH, unsigned outW, unsigned outH, int pq, int flags) {
    Run &r = g.run[K_SR];
    NVSDK_NGX_Result pr = ensureParams(r);
    if (NVSDK_NGX_FAILED(pr)) return (int)pr;
    NVSDK_NGX_DLSS_Create_Params cp;
    memset(&cp, 0, sizeof(cp));
    cp.Feature.InWidth = inW;
    cp.Feature.InHeight = inH;
    cp.Feature.InTargetWidth = outW;
    cp.Feature.InTargetHeight = outH;
    cp.Feature.InPerfQualityValue = (NVSDK_NGX_PerfQuality_Value)pq;
    cp.InFeatureCreateFlags = flags;
    NVSDK_NGX_Result res = NGX_VULKAN_CREATE_DLSS_EXT1(g.dev, cmd, 1, 1, &r.h, r.params, &cp);
    fprintf(stderr, "[nvg_ngx_probe] CreateFeature1(SuperSampling %ux%u -> %ux%u pq %d flags 0x%x) -> 0x%08x\n",
            inW, inH, outW, outH, pq, (unsigned)flags, (unsigned)res);
    if (NVSDK_NGX_FAILED(res)) { r.h = nullptr; return (int)res; }
    r.inW = inW; r.inH = inH; r.outW = outW; r.outH = outH; r.pq = pq; r.flags = flags;
    return (int)res;
}

API int nvg_ngx_probe_dlss_create(VkCommandBuffer cmd) {
    if (!g.inited) return (int)NVSDK_NGX_Result_FAIL_NotInitialized;
    if (g.run[K_SR].h) return NVSDK_NGX_Result_Success;
    return srCreate(cmd, kInW, kInH, kOutW, kOutH, NVSDK_NGX_PerfQuality_Value_MaxPerf,
                    NVSDK_NGX_DLSS_Feature_Flags_MVLowRes | NVSDK_NGX_DLSS_Feature_Flags_AutoExposure);
}

static int srEval(VkCommandBuffer cmd, unsigned pattern, int reset) {
    Run &r = g.run[K_SR];
    if (!r.h) return (int)NVSDK_NGX_Result_FAIL_FeatureNotFound;
    if (!ensureVk()) return (int)NVSDK_NGX_Result_FAIL_PlatformError;
    if (pattern > NVG_NGX_PATTERN_GRADIENT_CHECKER) return (int)NVSDK_NGX_Result_FAIL_InvalidParameter;
    Prof pf;
    const bool reuse = g.reuse && !reset && r.recorded && r.imgs.size() == 3 && r.pattern == pattern && !r.ana;
    r.ana = false; r.scale = 1.f;
    if (reuse) {
        recordReuseBarrier(cmd);
        pf.mark("barrier");
    } else {
        freeRunResources(r);
        pf.mark("free");
        r.pattern = pattern;
        r.imgs.resize(3);
    }
    bool mvLow = (r.flags & NVSDK_NGX_DLSS_Feature_Flags_MVLowRes) != 0;
    uint32_t mvW = mvLow ? r.inW : r.outW, mvH = mvLow ? r.inH : r.outH;
    Img &color = r.imgs[0], &mv = r.imgs[1], &depth = r.imgs[2];
    if (!reuse) {
        VkResult vr;
        if ((vr = makeImage(color, VK_FORMAT_R16G16B16A16_SFLOAT, r.inW, r.inH)) != VK_SUCCESS ||
            (vr = makeImage(mv, VK_FORMAT_R16G16_SFLOAT, mvW, mvH)) != VK_SUCCESS ||
            (vr = makeImage(depth, VK_FORMAT_R32_SFLOAT, r.inW, r.inH)) != VK_SUCCESS ||
            (vr = makeImage(r.out, VK_FORMAT_R16G16B16A16_SFLOAT, r.outW, r.outH)) != VK_SUCCESS || !makeReadback(r)) {
            fprintf(stderr, "[nvg_ngx_probe] SR image creation -> VkResult %d\n", (int)vr);
            freeRunResources(r);
            return (int)NVSDK_NGX_Result_FAIL_OutOfGPUMemory;
        }
        pf.mark("images");
        std::vector<uint8_t> colorBytes;
        buildPattern(r, pattern, color, colorBytes);
        pf.mark("pattern");
        std::vector<InputSpec> specs = {
            {&color, pattern == NVG_NGX_PATTERN_FLAT ? nullptr : &colorBytes, {0.25f, 0.5f, 0.75f, 1.f}},
            {&mv, nullptr, {0.f, 0.f, 0.f, 0.f}},
            {&depth, nullptr, {0.5f, 0.f, 0.f, 0.f}}};
        if (!recordInputs(cmd, r, specs)) { freeRunResources(r); return (int)NVSDK_NGX_Result_FAIL_OutOfGPUMemory; }
        pf.mark("inputs");
    }
    VkImageSubresourceRange rng = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    NVSDK_NGX_Resource_VK rColor = NVSDK_NGX_Create_ImageView_Resource_VK(color.view, color.img, rng, color.fmt, color.w, color.h, false);
    NVSDK_NGX_Resource_VK rMv = NVSDK_NGX_Create_ImageView_Resource_VK(mv.view, mv.img, rng, mv.fmt, mv.w, mv.h, false);
    NVSDK_NGX_Resource_VK rDepth = NVSDK_NGX_Create_ImageView_Resource_VK(depth.view, depth.img, rng, depth.fmt, depth.w, depth.h, false);
    NVSDK_NGX_Resource_VK rOut = NVSDK_NGX_Create_ImageView_Resource_VK(r.out.view, r.out.img, rng, r.out.fmt, r.out.w, r.out.h, true);
    NVSDK_NGX_VK_DLSS_Eval_Params ep;
    memset(&ep, 0, sizeof(ep));
    ep.Feature.pInColor = &rColor;
    ep.Feature.pInOutput = &rOut;
    ep.pInDepth = &rDepth;
    ep.pInMotionVectors = &rMv;
    ep.InRenderSubrectDimensions.Width = r.inW;
    ep.InRenderSubrectDimensions.Height = r.inH;
    ep.InReset = reset;
    ep.InMVScaleX = 1.0f;
    ep.InMVScaleY = 1.0f;
    ep.InPreExposure = 1.0f;
    ep.InExposureScale = 1.0f;
    tsBegin(r, cmd);
    NVSDK_NGX_Result res = NGX_VULKAN_EVALUATE_DLSS_EXT(cmd, r.h, r.params, &ep);
    tsEnd(r, cmd);
    pf.mark("ngx");
    fprintf(stderr, "[nvg_ngx_probe] EvaluateFeature(DLSS) pattern %u reset %d -> 0x%08x\n", pattern, reset, (unsigned)res);
    if (NVSDK_NGX_FAILED(res)) { r.recorded = false; return (int)res; }
    recordReadback(cmd, r);
    pf.mark("readback");
    pf.done("SR", reuse);
    return (int)res;
}

API int nvg_ngx_probe_dlss_eval(VkCommandBuffer cmd) { return srEval(cmd, NVG_NGX_PATTERN_FLAT, 1); }

API int nvg_ngx_probe_dlss_eval_result(float rgba_center[4], unsigned *nonzero_pixels) {
    Run &r = g.run[K_SR];
    if (!r.recorded || !r.rb.mem) return -1;
    void *p = nullptr;
    if (g.MapMemory(g.dev, r.rb.mem, 0, r.rb.size, 0, &p) != VK_SUCCESS || !p) return -2;
    const uint16_t *px = (const uint16_t *)p;
    uint32_t w = r.out.w, h = r.out.h;
    unsigned nz = 0;
    for (size_t i = 0; i < (size_t)w * h; ++i)
        if (px[i * 4] | px[i * 4 + 1] | px[i * 4 + 2]) ++nz;
    size_t c = ((size_t)(h / 2) * w + w / 2) * 4;
    if (rgba_center) for (int k = 0; k < 4; ++k) rgba_center[k] = half2float(px[c + k]);
    if (nonzero_pixels) *nonzero_pixels = nz;
    fprintf(stderr, "[nvg_ngx_probe] DLSS output: %u/%u nonzero pixels, centre=(%f,%f,%f,%f)\n", nz,
            w * h, half2float(px[c]), half2float(px[c + 1]), half2float(px[c + 2]), half2float(px[c + 3]));
    g.UnmapMemory(g.dev, r.rb.mem);
    return 0;
}

static int releaseRun(Kind k, const char *name) {
    Run &r = g.run[k];
    NVSDK_NGX_Result res = NVSDK_NGX_Result_Success;
    if (r.h) {
        res = NVSDK_NGX_VULKAN_ReleaseFeature(r.h);
        fprintf(stderr, "[nvg_ngx_probe] ReleaseFeature(%s) -> 0x%08x\n", name, (unsigned)res);
        r.h = nullptr;
    }
    freeRunResources(r);
    return (int)res;
}

API int nvg_ngx_probe_dlss_release(void) { return releaseRun(K_SR, "DLSS SR"); }

API int nvg_ngx_probe_shutdown(void) {
    releaseRun(K_SR, "DLSS SR");
    releaseRun(K_RR, "DLSS RR");
    releaseRun(K_FG, "DLSS FG");
    for (int k = 0; k < K_COUNT; ++k) {
        Run &r = g.run[k];
        if (r.params) { NVSDK_NGX_VULKAN_DestroyParameters(r.params); r.params = nullptr; }
        if (r.qp && g.DestroyQueryPool) { g.DestroyQueryPool(g.dev, r.qp, nullptr); r.qp = VK_NULL_HANDLE; }
    }
    if (g.caps) { NVSDK_NGX_VULKAN_DestroyParameters(g.caps); g.caps = nullptr; }
    NVSDK_NGX_Result r = NVSDK_NGX_Result_Success;
    if (g.inited) {
        r = NVSDK_NGX_VULKAN_Shutdown1(g.dev);
        fprintf(stderr, "[nvg_ngx_probe] Shutdown1 -> 0x%08x\n", (unsigned)r);
        g.inited = false;
    }
    return (int)r;
}

API const char *nvg_ngx_probe_sdk_version(void) { return "NVIDIA DLSS SDK v310.9.16 (NVSDK_NGX_Version_API)"; }

API int nvg_ngx_probe_required_extensions(unsigned *n_inst, const char ***inst_exts,
                                          unsigned *n_dev, const char ***dev_exts) {
    NVSDK_NGX_Result r = NVSDK_NGX_VULKAN_RequiredExtensions(n_inst, inst_exts, n_dev, dev_exts);
    fprintf(stderr, "[nvg_ngx_probe] RequiredExtensions -> 0x%08x\n", (unsigned)r);
    return (int)r;
}

// =========================================================================================== v2

API int nvg_ngx_probe_api_version(void) { return NVG_NGX_PROBE_API_VERSION; }

API int nvg_ngx_probe_set_reuse(int on) {
    int prev = g.reuse ? 1 : 0;
    g.reuse = on != 0;
    fprintf(stderr, "[nvg_ngx_probe] reuse %d (was %d)\n", g.reuse ? 1 : 0, prev);
    return prev;
}

API int nvg_ngx_probe_set_queue_family(uint32_t family) {
    g.queueFamily = family;
    g.tsQueried = false;
    return 0;
}

API int nvg_ngx_probe_feature_requirements(int feature, VkInstance instance, VkPhysicalDevice pd,
                                           const char *app_data_dir, const char *snippet_dir,
                                           int *supported_bits, unsigned *min_hw_arch, char *min_os) {
    if (!instance || !pd) return (int)NVSDK_NGX_Result_FAIL_InvalidParameter;
    Discovery d(feature, app_data_dir, snippet_dir);
    NVSDK_NGX_FeatureRequirement req;
    memset(&req, 0, sizeof(req));
    NVSDK_NGX_Result r = NVSDK_NGX_VULKAN_GetFeatureRequirements(instance, pd, &d.di, &req);
    fprintf(stderr, "[nvg_ngx_probe] GetFeatureRequirements(feature %d) -> 0x%08x supported=0x%x minArch=0x%x minOS=%.64s\n",
            feature, (unsigned)r, (unsigned)req.FeatureSupported, req.MinHWArchitecture, req.MinOSVersion);
    if (supported_bits) *supported_bits = (int)req.FeatureSupported;
    if (min_hw_arch) *min_hw_arch = req.MinHWArchitecture;
    if (min_os) { memcpy(min_os, req.MinOSVersion, sizeof(req.MinOSVersion)); min_os[255] = 0; }
    return (int)r;
}

API int nvg_ngx_probe_feature_extensions(int feature, VkInstance instance, VkPhysicalDevice pd,
                                         const char *app_data_dir, const char *snippet_dir,
                                         unsigned *n_inst, const VkExtensionProperties **inst_exts,
                                         unsigned *n_dev, const VkExtensionProperties **dev_exts) {
    Discovery d(feature, app_data_dir, snippet_dir);
    uint32_t ni = 0, nd = 0;
    VkExtensionProperties *ie = nullptr, *de = nullptr;
    NVSDK_NGX_Result r = NVSDK_NGX_VULKAN_GetFeatureInstanceExtensionRequirements(&d.di, &ni, &ie);
    fprintf(stderr, "[nvg_ngx_probe] GetFeatureInstanceExtensionRequirements(feature %d) -> 0x%08x count %u\n", feature, (unsigned)r, ni);
    for (uint32_t i = 0; NVSDK_NGX_SUCCEED(r) && ie && i < ni; ++i) fprintf(stderr, "[nvg_ngx_probe]   instance ext %s\n", ie[i].extensionName);
    if (n_inst) *n_inst = NVSDK_NGX_SUCCEED(r) ? ni : 0;
    if (inst_exts) *inst_exts = NVSDK_NGX_SUCCEED(r) ? ie : nullptr;
    if (n_dev) *n_dev = 0;
    if (dev_exts) *dev_exts = nullptr;
    if (NVSDK_NGX_FAILED(r) || !instance || !pd) return (int)r;
    NVSDK_NGX_Result r2 = NVSDK_NGX_VULKAN_GetFeatureDeviceExtensionRequirements(instance, pd, &d.di, &nd, &de);
    fprintf(stderr, "[nvg_ngx_probe] GetFeatureDeviceExtensionRequirements(feature %d) -> 0x%08x count %u\n", feature, (unsigned)r2, nd);
    for (uint32_t i = 0; NVSDK_NGX_SUCCEED(r2) && de && i < nd; ++i) fprintf(stderr, "[nvg_ngx_probe]   device ext %s\n", de[i].extensionName);
    if (NVSDK_NGX_SUCCEED(r2)) {
        if (n_dev) *n_dev = nd;
        if (dev_exts) *dev_exts = de;
    }
    return (int)r2;
}

// --- DLSS SR / DLAA ---

API int nvg_ngx_probe_dlss_optimal(unsigned out_w, unsigned out_h, int perf_quality,
                                   unsigned *in_w, unsigned *in_h,
                                   unsigned *min_w, unsigned *min_h, unsigned *max_w, unsigned *max_h) {
    if (!g.inited) return (int)NVSDK_NGX_Result_FAIL_NotInitialized;
    NVSDK_NGX_Result r0 = ensureCaps();
    if (NVSDK_NGX_FAILED(r0)) return (int)r0;
    unsigned ow = 0, oh = 0, mxw = 0, mxh = 0, mnw = 0, mnh = 0; float sharp = 0.f;
    NVSDK_NGX_Result r = NGX_DLSS_GET_OPTIMAL_SETTINGS(g.caps, out_w, out_h, (NVSDK_NGX_PerfQuality_Value)perf_quality,
                                                       &ow, &oh, &mxw, &mxh, &mnw, &mnh, &sharp);
    fprintf(stderr, "[nvg_ngx_probe] DLSS optimal settings %ux%u pq %d -> 0x%08x render %ux%u (min %ux%u max %ux%u)\n",
            out_w, out_h, perf_quality, (unsigned)r, ow, oh, mnw, mnh, mxw, mxh);
    if (in_w) *in_w = ow;
    if (in_h) *in_h = oh;
    if (min_w) *min_w = mnw;
    if (min_h) *min_h = mnh;
    if (max_w) *max_w = mxw;
    if (max_h) *max_h = mxh;
    return (int)r;
}

API int nvg_ngx_probe_dlss_create2(VkCommandBuffer cmd, unsigned in_w, unsigned in_h, unsigned out_w, unsigned out_h,
                                   int perf_quality, int flags) {
    if (!g.inited) return (int)NVSDK_NGX_Result_FAIL_NotInitialized;
    if (g.run[K_SR].h) return (int)NVSDK_NGX_Result_FAIL_FeatureAlreadyExists;
    if (!validDims(in_w, in_h, out_w, out_h, perf_quality)) return (int)NVSDK_NGX_Result_FAIL_InvalidParameter;
    return srCreate(cmd, in_w, in_h, out_w, out_h, perf_quality, flags);
}

API int nvg_ngx_probe_dlss_eval2(VkCommandBuffer cmd, unsigned pattern, int reset) { return srEval(cmd, pattern, reset); }

API int nvg_ngx_probe_dlss_eval_jitter(VkCommandBuffer cmd, float sdx, float sdy, float jx, float jy, float scale, int reset) {
    Run &r = g.run[K_SR];
    if (!r.h) return (int)NVSDK_NGX_Result_FAIL_FeatureNotFound;
    if (!ensureVk()) return (int)NVSDK_NGX_Result_FAIL_PlatformError;
    if (!(sdx >= -0.5f && sdx <= 0.5f && sdy >= -0.5f && sdy <= 0.5f && scale > 0.f && scale <= 64.f))
        return (int)NVSDK_NGX_Result_FAIL_InvalidParameter;
    freeRunResources(r);
    r.imgs.resize(3); r.ana = true; r.scale = scale; r.pattern = ~0u;
    bool mvLow = (r.flags & NVSDK_NGX_DLSS_Feature_Flags_MVLowRes) != 0;
    uint32_t mvW = mvLow ? r.inW : r.outW, mvH = mvLow ? r.inH : r.outH;
    Img &color = r.imgs[0], &mv = r.imgs[1], &depth = r.imgs[2];
    VkResult vr;
    if ((vr = makeImage(color, VK_FORMAT_R16G16B16A16_SFLOAT, r.inW, r.inH)) != VK_SUCCESS ||
        (vr = makeImage(mv, VK_FORMAT_R16G16_SFLOAT, mvW, mvH)) != VK_SUCCESS ||
        (vr = makeImage(depth, VK_FORMAT_R32_SFLOAT, r.inW, r.inH)) != VK_SUCCESS ||
        (vr = makeImage(r.out, VK_FORMAT_R16G16B16A16_SFLOAT, r.outW, r.outH)) != VK_SUCCESS || !makeReadback(r)) {
        fprintf(stderr, "[nvg_ngx_probe] SR jitter image creation -> VkResult %d\n", (int)vr);
        freeRunResources(r);
        return (int)NVSDK_NGX_Result_FAIL_OutOfGPUMemory;
    }
    std::vector<uint8_t> colorBytes((size_t)color.w * color.h * fmtBytes(color.fmt));
    const uint32_t bpp = fmtBytes(color.fmt);
    for (uint32_t y = 0; y < color.h; ++y)
        for (uint32_t x = 0; x < color.w; ++x) {
            float v[4];
            patScene(((float)x + 0.5f + sdx) / (float)color.w, ((float)y + 0.5f + sdy) / (float)color.h, r.outW, r.outH, scale, v);
            packPixel(color.fmt, v, &colorBytes[((size_t)y * color.w + x) * bpp]);
        }
    std::vector<InputSpec> specs = {
        {&color, &colorBytes, {0.f, 0.f, 0.f, 1.f}},
        {&mv, nullptr, {0.f, 0.f, 0.f, 0.f}},
        {&depth, nullptr, {0.5f, 0.f, 0.f, 0.f}}};
    if (!recordInputs(cmd, r, specs)) { freeRunResources(r); return (int)NVSDK_NGX_Result_FAIL_OutOfGPUMemory; }
    VkImageSubresourceRange rng = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    NVSDK_NGX_Resource_VK rColor = NVSDK_NGX_Create_ImageView_Resource_VK(color.view, color.img, rng, color.fmt, color.w, color.h, false);
    NVSDK_NGX_Resource_VK rMv = NVSDK_NGX_Create_ImageView_Resource_VK(mv.view, mv.img, rng, mv.fmt, mv.w, mv.h, false);
    NVSDK_NGX_Resource_VK rDepth = NVSDK_NGX_Create_ImageView_Resource_VK(depth.view, depth.img, rng, depth.fmt, depth.w, depth.h, false);
    NVSDK_NGX_Resource_VK rOut = NVSDK_NGX_Create_ImageView_Resource_VK(r.out.view, r.out.img, rng, r.out.fmt, r.out.w, r.out.h, true);
    NVSDK_NGX_VK_DLSS_Eval_Params ep;
    memset(&ep, 0, sizeof(ep));
    ep.Feature.pInColor = &rColor;
    ep.Feature.pInOutput = &rOut;
    ep.pInDepth = &rDepth;
    ep.pInMotionVectors = &rMv;
    ep.InRenderSubrectDimensions.Width = r.inW;
    ep.InRenderSubrectDimensions.Height = r.inH;
    ep.InReset = reset;
    ep.InJitterOffsetX = jx;
    ep.InJitterOffsetY = jy;
    ep.InMVScaleX = 1.0f;
    ep.InMVScaleY = 1.0f;
    ep.InPreExposure = 1.0f;
    ep.InExposureScale = 1.0f;
    tsBegin(r, cmd);
    NVSDK_NGX_Result res = NGX_VULKAN_EVALUATE_DLSS_EXT(cmd, r.h, r.params, &ep);
    tsEnd(r, cmd);
    if (reset || getenv("NVG_NGX_PROFILE"))
        fprintf(stderr, "[nvg_ngx_probe] EvaluateFeature(DLSS jitter) sample (%.3f,%.3f) jitter (%.3f,%.3f) scale %.2f flags 0x%x reset %d -> 0x%08x\n",
                sdx, sdy, jx, jy, scale, (unsigned)r.flags, reset, (unsigned)res);
    if (NVSDK_NGX_FAILED(res)) { r.recorded = false; return (int)res; }
    recordReadback(cmd, r);
    return (int)res;
}

API int nvg_ngx_probe_dlss_stats(nvg_ngx_probe_stats *out) { return computeStats(K_SR, g.run[K_SR], out); }

// --- Ray Reconstruction (DLSS-D) ---

API int nvg_ngx_probe_rr_caps(int *available, int *needs_update, unsigned *min_driver, int *init_result) {
    if (!g.inited) return (int)NVSDK_NGX_Result_FAIL_NotInitialized;
    NVSDK_NGX_Result r0 = ensureCaps();
    if (NVSDK_NGX_FAILED(r0)) return (int)r0;
    int avail = 0, upd = 0, initRes = 0;
    unsigned maj = 0, min = 0;
    NVSDK_NGX_Result r1 = NVSDK_NGX_Parameter_GetI(g.caps, NVSDK_NGX_Parameter_SuperSamplingDenoising_Available, &avail);
    NVSDK_NGX_Parameter_GetI(g.caps, NVSDK_NGX_Parameter_SuperSamplingDenoising_NeedsUpdatedDriver, &upd);
    NVSDK_NGX_Parameter_GetUI(g.caps, NVSDK_NGX_Parameter_SuperSamplingDenoising_MinDriverVersionMajor, &maj);
    NVSDK_NGX_Parameter_GetUI(g.caps, NVSDK_NGX_Parameter_SuperSamplingDenoising_MinDriverVersionMinor, &min);
    NVSDK_NGX_Parameter_GetI(g.caps, NVSDK_NGX_Parameter_SuperSamplingDenoising_FeatureInitResult, &initRes);
    fprintf(stderr, "[nvg_ngx_probe] DLSS RR: Available=%d NeedsUpdatedDriver=%d MinDriver=%u.%u FeatureInitResult=0x%08x (Get -> 0x%08x)\n",
            avail, upd, maj, min, (unsigned)initRes, (unsigned)r1);
    if (available) *available = avail;
    if (needs_update) *needs_update = upd;
    if (min_driver) *min_driver = (maj << 16) | (min & 0xffff);
    if (init_result) *init_result = initRes;
    return (int)r1;
}

API int nvg_ngx_probe_rr_create(VkCommandBuffer cmd, unsigned in_w, unsigned in_h, unsigned out_w, unsigned out_h,
                                int perf_quality, int flags) {
    if (!g.inited) return (int)NVSDK_NGX_Result_FAIL_NotInitialized;
    Run &r = g.run[K_RR];
    if (r.h) return (int)NVSDK_NGX_Result_FAIL_FeatureAlreadyExists;
    if (!validDims(in_w, in_h, out_w, out_h, perf_quality)) return (int)NVSDK_NGX_Result_FAIL_InvalidParameter;
    NVSDK_NGX_Result pr = ensureParams(r);
    if (NVSDK_NGX_FAILED(pr)) return (int)pr;
    NVSDK_NGX_DLSSD_Create_Params cp;
    memset(&cp, 0, sizeof(cp));
    cp.InDenoiseMode = NVSDK_NGX_DLSS_Denoise_Mode_DLUnified;
    cp.InRoughnessMode = NVSDK_NGX_DLSS_Roughness_Mode_Unpacked;
    cp.InUseHWDepth = NVSDK_NGX_DLSS_Depth_Type_Linear;
    cp.InWidth = in_w; cp.InHeight = in_h; cp.InTargetWidth = out_w; cp.InTargetHeight = out_h;
    cp.InPerfQualityValue = (NVSDK_NGX_PerfQuality_Value)perf_quality;
    cp.InFeatureCreateFlags = flags;
    cp.InEnableOutputSubrects = false;
    NVSDK_NGX_Result res = NGX_VULKAN_CREATE_DLSSD_EXT1(g.dev, cmd, 1, 1, &r.h, r.params, &cp);
    fprintf(stderr, "[nvg_ngx_probe] CreateFeature1(RayReconstruction %ux%u -> %ux%u pq %d flags 0x%x) -> 0x%08x\n",
            in_w, in_h, out_w, out_h, perf_quality, (unsigned)flags, (unsigned)res);
    if (NVSDK_NGX_FAILED(res)) { r.h = nullptr; return (int)res; }
    r.inW = in_w; r.inH = in_h; r.outW = out_w; r.outH = out_h; r.pq = perf_quality; r.flags = flags;
    return (int)res;
}

API int nvg_ngx_probe_rr_eval(VkCommandBuffer cmd, unsigned pattern, int reset) {
    Run &r = g.run[K_RR];
    if (!r.h) return (int)NVSDK_NGX_Result_FAIL_FeatureNotFound;
    if (!ensureVk()) return (int)NVSDK_NGX_Result_FAIL_PlatformError;
    if (pattern > NVG_NGX_PATTERN_GRADIENT_CHECKER) return (int)NVSDK_NGX_Result_FAIL_InvalidParameter;
    enum { COLOR, DIFF, SPEC, NORM, ROUGH, DEPTH, MV, SPECHIT, N };
    Prof pf;
    const bool reuse = g.reuse && !reset && r.recorded && r.imgs.size() == N && r.pattern == pattern;
    if (reuse) {
        recordReuseBarrier(cmd);
        pf.mark("barrier");
    } else {
        freeRunResources(r);
        pf.mark("free");
        r.pattern = pattern;
        r.imgs.resize(N);
    }
    bool mvLow = (r.flags & NVSDK_NGX_DLSS_Feature_Flags_MVLowRes) != 0;
    uint32_t mvW = mvLow ? r.inW : r.outW, mvH = mvLow ? r.inH : r.outH;
    if (!reuse) {
        const VkFormat fmts[N] = {VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R16G16B16A16_SFLOAT,
                                  VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R16_SFLOAT, VK_FORMAT_R32_SFLOAT,
                                  VK_FORMAT_R16G16_SFLOAT, VK_FORMAT_R16_SFLOAT};
        VkResult vr = VK_SUCCESS;
        for (int i = 0; i < N && vr == VK_SUCCESS; ++i)
            vr = makeImage(r.imgs[i], fmts[i], i == MV ? mvW : r.inW, i == MV ? mvH : r.inH);
        if (vr == VK_SUCCESS) vr = makeImage(r.out, VK_FORMAT_R16G16B16A16_SFLOAT, r.outW, r.outH);
        if (vr != VK_SUCCESS || !makeReadback(r)) {
            fprintf(stderr, "[nvg_ngx_probe] RR image creation -> VkResult %d\n", (int)vr);
            freeRunResources(r);
            return (int)NVSDK_NGX_Result_FAIL_OutOfGPUMemory;
        }
        pf.mark("images");
        std::vector<uint8_t> colorBytes;
        buildPattern(r, pattern, r.imgs[COLOR], colorBytes);
        pf.mark("pattern");
        std::vector<InputSpec> specs = {
            {&r.imgs[COLOR], pattern == NVG_NGX_PATTERN_FLAT ? nullptr : &colorBytes, {0.25f, 0.5f, 0.75f, 1.f}},
            {&r.imgs[DIFF], nullptr, {0.5f, 0.5f, 0.5f, 1.f}},
            {&r.imgs[SPEC], nullptr, {0.04f, 0.04f, 0.04f, 1.f}},
            {&r.imgs[NORM], nullptr, {0.f, 0.f, -1.f, 0.f}},
            {&r.imgs[ROUGH], nullptr, {0.5f, 0.f, 0.f, 0.f}},
            {&r.imgs[DEPTH], nullptr, {10.f, 0.f, 0.f, 0.f}},
            {&r.imgs[MV], nullptr, {0.f, 0.f, 0.f, 0.f}},
            {&r.imgs[SPECHIT], nullptr, {10.f, 0.f, 0.f, 0.f}}};
        if (!recordInputs(cmd, r, specs)) { freeRunResources(r); return (int)NVSDK_NGX_Result_FAIL_OutOfGPUMemory; }
        pf.mark("inputs");
    }
    VkImageSubresourceRange rng = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    NVSDK_NGX_Resource_VK res[N];
    for (int i = 0; i < N; ++i)
        res[i] = NVSDK_NGX_Create_ImageView_Resource_VK(r.imgs[i].view, r.imgs[i].img, rng, r.imgs[i].fmt, r.imgs[i].w, r.imgs[i].h, false);
    NVSDK_NGX_Resource_VK rOut = NVSDK_NGX_Create_ImageView_Resource_VK(r.out.view, r.out.img, rng, r.out.fmt, r.out.w, r.out.h, true);
    static float worldToView[16], viewToClip[16], clipToView[16];
    identity(worldToView);
    perspective((float)r.inW / (float)r.inH, viewToClip, clipToView);
    NVSDK_NGX_VK_DLSSD_Eval_Params ep;
    memset(&ep, 0, sizeof(ep));
    ep.pInColor = &res[COLOR];
    ep.pInDiffuseAlbedo = &res[DIFF];
    ep.pInSpecularAlbedo = &res[SPEC];
    ep.pInNormals = &res[NORM];
    ep.pInRoughness = &res[ROUGH];
    ep.pInDepth = &res[DEPTH];
    ep.pInMotionVectors = &res[MV];
    ep.pInSpecularHitDistance = &res[SPECHIT];
    ep.pInOutput = &rOut;
    ep.pInWorldToViewMatrix = worldToView;
    ep.pInViewToClipMatrix = viewToClip;
    ep.InRenderSubrectDimensions.Width = r.inW;
    ep.InRenderSubrectDimensions.Height = r.inH;
    ep.InReset = reset;
    ep.InMVScaleX = 1.0f;
    ep.InMVScaleY = 1.0f;
    ep.InPreExposure = 1.0f;
    ep.InExposureScale = 1.0f;
    ep.InFrameTimeDeltaInMsec = 16.6667f;
    tsBegin(r, cmd);
    NVSDK_NGX_Result er = NGX_VULKAN_EVALUATE_DLSSD_EXT(cmd, r.h, r.params, &ep);
    tsEnd(r, cmd);
    pf.mark("ngx");
    fprintf(stderr, "[nvg_ngx_probe] EvaluateFeature(DLSS RR) pattern %u reset %d -> 0x%08x\n", pattern, reset, (unsigned)er);
    if (NVSDK_NGX_FAILED(er)) { r.recorded = false; return (int)er; }
    recordReadback(cmd, r);
    pf.mark("readback");
    pf.done("RR", reuse);
    return (int)er;
}

API int nvg_ngx_probe_rr_stats(nvg_ngx_probe_stats *out) { return computeStats(K_RR, g.run[K_RR], out); }

API int nvg_ngx_probe_rr_release(void) { return releaseRun(K_RR, "DLSS RR"); }

// --- Frame Generation / Multi Frame Generation (DLSS-G) ---

API int nvg_ngx_probe_fg_caps(int *available, int *needs_update, unsigned *min_driver, int *init_result,
                              unsigned *multi_frame_count_max) {
    if (!g.inited) return (int)NVSDK_NGX_Result_FAIL_NotInitialized;
    NVSDK_NGX_Result r0 = ensureCaps();
    if (NVSDK_NGX_FAILED(r0)) return (int)r0;
    int avail = 0, upd = 0, initRes = 0;
    unsigned maj = 0, min = 0, mfcMax = 0;
    NVSDK_NGX_Result r1 = NVSDK_NGX_Parameter_GetI(g.caps, NVSDK_NGX_Parameter_FrameGeneration_Available, &avail);
    NVSDK_NGX_Parameter_GetI(g.caps, NVSDK_NGX_Parameter_FrameGeneration_NeedsUpdatedDriver, &upd);
    NVSDK_NGX_Parameter_GetUI(g.caps, NVSDK_NGX_Parameter_FrameGeneration_MinDriverVersionMajor, &maj);
    NVSDK_NGX_Parameter_GetUI(g.caps, NVSDK_NGX_Parameter_FrameGeneration_MinDriverVersionMinor, &min);
    NVSDK_NGX_Parameter_GetI(g.caps, NVSDK_NGX_Parameter_FrameGeneration_FeatureInitResult, &initRes);
    NVSDK_NGX_Result r2 = NVSDK_NGX_Parameter_GetUI(g.caps, NVSDK_NGX_DLSSG_Parameter_MultiFrameCountMax, &mfcMax);
    if (NVSDK_NGX_FAILED(r2)) mfcMax = 0;
    fprintf(stderr, "[nvg_ngx_probe] DLSS FG: Available=%d NeedsUpdatedDriver=%d MinDriver=%u.%u FeatureInitResult=0x%08x "
            "MultiFrameCountMax=%u (Get -> 0x%08x / 0x%08x)\n",
            avail, upd, maj, min, (unsigned)initRes, mfcMax, (unsigned)r1, (unsigned)r2);
    if (available) *available = avail;
    if (needs_update) *needs_update = upd;
    if (min_driver) *min_driver = (maj << 16) | (min & 0xffff);
    if (init_result) *init_result = initRes;
    if (multi_frame_count_max) *multi_frame_count_max = mfcMax;
    return (int)r1;
}

API int nvg_ngx_probe_fg_create(VkCommandBuffer cmd, unsigned w, unsigned h, VkFormat backbuffer_format) {
    if (!g.inited) return (int)NVSDK_NGX_Result_FAIL_NotInitialized;
    Run &r = g.run[K_FG];
    if (r.h) return (int)NVSDK_NGX_Result_FAIL_FeatureAlreadyExists;
    if (!w || !h || (backbuffer_format != VK_FORMAT_R8G8B8A8_UNORM && backbuffer_format != VK_FORMAT_R16G16B16A16_SFLOAT))
        return (int)NVSDK_NGX_Result_FAIL_InvalidParameter;
    NVSDK_NGX_Result pr = ensureParams(r);
    if (NVSDK_NGX_FAILED(pr)) return (int)pr;
    NVSDK_NGX_Parameter_SetUI(r.params, NVSDK_NGX_Parameter_CreationNodeMask, 1);
    NVSDK_NGX_Parameter_SetUI(r.params, NVSDK_NGX_Parameter_VisibilityNodeMask, 1);
    NVSDK_NGX_Parameter_SetUI(r.params, NVSDK_NGX_Parameter_Width, w);
    NVSDK_NGX_Parameter_SetUI(r.params, NVSDK_NGX_Parameter_Height, h);
    NVSDK_NGX_Parameter_SetUI(r.params, NVSDK_NGX_DLSSG_Parameter_Width, w);
    NVSDK_NGX_Parameter_SetUI(r.params, NVSDK_NGX_DLSSG_Parameter_Height, h);
    NVSDK_NGX_Parameter_SetUI(r.params, NVSDK_NGX_DLSSG_Parameter_InternalWidth, w);
    NVSDK_NGX_Parameter_SetUI(r.params, NVSDK_NGX_DLSSG_Parameter_InternalHeight, h);
    NVSDK_NGX_Parameter_SetUI(r.params, NVSDK_NGX_DLSSG_Parameter_BackbufferFormat, (unsigned)backbuffer_format);
    NVSDK_NGX_Result res = NVSDK_NGX_VULKAN_CreateFeature1(g.dev, cmd, NVSDK_NGX_Feature_FrameGeneration, r.params, &r.h);
    fprintf(stderr, "[nvg_ngx_probe] CreateFeature1(FrameGeneration %ux%u format %d) -> 0x%08x\n", w, h, (int)backbuffer_format,
            (unsigned)res);
    if (NVSDK_NGX_FAILED(res)) { r.h = nullptr; return (int)res; }
    r.inW = r.outW = w; r.inH = r.outH = h; r.outFmt = backbuffer_format; r.fgFrameId = 0;
    return (int)res;
}

API int nvg_ngx_probe_fg_eval(VkCommandBuffer cmd, int prev_shift_px, int cur_shift_px,
                              unsigned multi_frame_count, unsigned multi_frame_index, int reset) {
    Run &r = g.run[K_FG];
    if (!r.h) return (int)NVSDK_NGX_Result_FAIL_FeatureNotFound;
    if (!ensureVk()) return (int)NVSDK_NGX_Result_FAIL_PlatformError;
    if (multi_frame_count < 1 || multi_frame_index < 1 || multi_frame_index > multi_frame_count)
        return (int)NVSDK_NGX_Result_FAIL_InvalidParameter;
    enum { BB, DEPTH, MV, N };
    Prof pf;
    // Reuso: mismas imagenes; MV y depth no cambian si el movimiento (prev - cur) es el mismo, y el backbuffer solo
    // depende de cur modulo 64, asi que se copia de un staging ya subido para ese desplazamiento.
    bool reuse = g.reuse && !reset && r.recorded && r.imgs.size() == N &&
                 prev_shift_px - cur_shift_px == r.prevShift - r.curShift && multi_frame_count == r.mfc;
    Run::FgStage *stage = nullptr;
    if (reuse) {
        const int key = ((cur_shift_px % 64) + 64) % 64;
        for (auto &fs : r.fgStage) if (fs.ok && fs.key == key) { stage = &fs; break; }
        if (!stage)
            for (auto &fs : r.fgStage)
                if (!fs.ok) {
                    const Img &bb = r.imgs[BB];
                    uint32_t bpp = fmtBytes(bb.fmt);
                    std::vector<uint8_t> bytes((size_t)bb.w * bb.h * bpp);
                    for (uint32_t y = 0; y < bb.h; ++y)
                        for (uint32_t x = 0; x < bb.w; ++x) {
                            float v[4];
                            patPeriodic((float)x - (float)cur_shift_px, y, bb.h, v);
                            packPixel(bb.fmt, v, &bytes[((size_t)y * bb.w + x) * bpp]);
                        }
                    void *p = nullptr;
                    if (makeHostBuffer(fs.b, bytes.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT) != VK_SUCCESS ||
                        mapMem(fs.b.mem, fs.b.size, &p) != VK_SUCCESS || !p) { freeBuf(fs.b); break; }
                    copyToMapped(p, bytes.data(), bytes.size());
                    unmapMem(fs.b.mem);
                    fs.ok = true; fs.key = key; stage = &fs;
                    pf.mark("stage");
                    break;
                }
        reuse = stage != nullptr;   // sin hueco en la cache: eval completo
    }
    if (reuse) {
        recordReuseBarrier(cmd);
        VkBufferImageCopy bic; memset(&bic, 0, sizeof(bic));
        bic.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        bic.imageExtent = {r.imgs[BB].w, r.imgs[BB].h, 1};
        g.CmdCopyBufferToImage(cmd, stage->b.buf, r.imgs[BB].img, VK_IMAGE_LAYOUT_GENERAL, 1, &bic);
        VkMemoryBarrier mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        mb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        mb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
        g.CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &mb, 0, nullptr,
                             0, nullptr);
        r.prevShift = prev_shift_px; r.curShift = cur_shift_px; r.mfi = multi_frame_index;
        pf.mark("inputs");
    } else {
        freeRunResources(r);
        pf.mark("free");
        r.prevShift = prev_shift_px; r.curShift = cur_shift_px; r.mfc = multi_frame_count; r.mfi = multi_frame_index;
        r.imgs.resize(N);
        VkResult vr;
        if ((vr = makeImage(r.imgs[BB], r.outFmt, r.outW, r.outH)) != VK_SUCCESS ||
            (vr = makeImage(r.imgs[DEPTH], VK_FORMAT_R32_SFLOAT, r.outW, r.outH)) != VK_SUCCESS ||
            (vr = makeImage(r.imgs[MV], VK_FORMAT_R16G16_SFLOAT, r.outW, r.outH)) != VK_SUCCESS ||
            (vr = makeImage(r.out, r.outFmt, r.outW, r.outH)) != VK_SUCCESS || !makeReadback(r)) {
            fprintf(stderr, "[nvg_ngx_probe] FG image creation -> VkResult %d\n", (int)vr);
            freeRunResources(r);
            return (int)NVSDK_NGX_Result_FAIL_OutOfGPUMemory;
        }
        pf.mark("images");
        const Img &bb = r.imgs[BB];
        uint32_t bpp = fmtBytes(bb.fmt);
        std::vector<uint8_t> bbBytes((size_t)bb.w * bb.h * bpp);
        for (uint32_t y = 0; y < bb.h; ++y)
            for (uint32_t x = 0; x < bb.w; ++x) {
                float v[4];
                patPeriodic((float)x - (float)cur_shift_px, y, bb.h, v);
                packPixel(bb.fmt, v, &bbBytes[((size_t)y * bb.w + x) * bpp]);
            }
        pf.mark("pattern");
        float mvx = (float)(prev_shift_px - cur_shift_px);
        std::vector<InputSpec> specs = {
            {&r.imgs[BB], &bbBytes, {0.f, 0.f, 0.f, 0.f}},
            {&r.imgs[DEPTH], nullptr, {0.5f, 0.f, 0.f, 0.f}},
            {&r.imgs[MV], nullptr, {mvx, 0.f, 0.f, 0.f}}};
        if (!recordInputs(cmd, r, specs)) { freeRunResources(r); return (int)NVSDK_NGX_Result_FAIL_OutOfGPUMemory; }
        pf.mark("inputs");
    }
    const Img &bb = r.imgs[BB];
    VkImageSubresourceRange rng = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    NVSDK_NGX_Resource_VK rBB = NVSDK_NGX_Create_ImageView_Resource_VK(bb.view, bb.img, rng, bb.fmt, bb.w, bb.h, false);
    NVSDK_NGX_Resource_VK rDepth = NVSDK_NGX_Create_ImageView_Resource_VK(r.imgs[DEPTH].view, r.imgs[DEPTH].img, rng,
                                                                          r.imgs[DEPTH].fmt, r.outW, r.outH, false);
    NVSDK_NGX_Resource_VK rMv = NVSDK_NGX_Create_ImageView_Resource_VK(r.imgs[MV].view, r.imgs[MV].img, rng, r.imgs[MV].fmt,
                                                                       r.outW, r.outH, false);
    NVSDK_NGX_Resource_VK rOut = NVSDK_NGX_Create_ImageView_Resource_VK(r.out.view, r.out.img, rng, r.out.fmt, r.outW, r.outH, true);

    // Parámetros obligatorios de la guía DLSS-FG (sección 6); el resto se deja sin fijar.
    static float viewToClip[16], clipToView[16], ident[16];
    perspective((float)r.outW / (float)r.outH, viewToClip, clipToView);
    identity(ident);
    NVSDK_NGX_Parameter *p = r.params;
    NVSDK_NGX_Parameter_SetVoidPointer(p, NVSDK_NGX_DLSSG_Parameter_Backbuffer, &rBB);
    NVSDK_NGX_Parameter_SetVoidPointer(p, NVSDK_NGX_DLSSG_Parameter_MVecs, &rMv);
    NVSDK_NGX_Parameter_SetVoidPointer(p, NVSDK_NGX_DLSSG_Parameter_Depth, &rDepth);
    NVSDK_NGX_Parameter_SetVoidPointer(p, NVSDK_NGX_DLSSG_Parameter_OutputInterpolated, &rOut);
    NVSDK_NGX_Parameter_SetVoidPointer(p, NVSDK_NGX_DLSSG_Parameter_HUDLess, nullptr);
    NVSDK_NGX_Parameter_SetVoidPointer(p, NVSDK_NGX_DLSSG_Parameter_UI, nullptr);
    NVSDK_NGX_Parameter_SetVoidPointer(p, NVSDK_NGX_DLSSG_Parameter_UIAlpha, nullptr);
    NVSDK_NGX_Parameter_SetVoidPointer(p, NVSDK_NGX_DLSSG_Parameter_BidirectionalDistortionField, nullptr);
    NVSDK_NGX_Parameter_SetVoidPointer(p, NVSDK_NGX_DLSSG_Parameter_OutputReal, nullptr);
    NVSDK_NGX_Parameter_SetVoidPointer(p, NVSDK_NGX_DLSSG_Parameter_OutputDisableInterpolation, nullptr);
    NVSDK_NGX_Parameter_SetUI(p, NVSDK_NGX_DLSSG_Parameter_MultiFrameCount, multi_frame_count);
    NVSDK_NGX_Parameter_SetUI(p, NVSDK_NGX_DLSSG_Parameter_MultiFrameIndex, multi_frame_index);
    if (multi_frame_index == 1) ++r.fgFrameId;
    NVSDK_NGX_Parameter_SetULL(p, NVSDK_NGX_DLSSG_Parameter_BackbufferFrameID, r.fgFrameId);
    NVSDK_NGX_Parameter_SetVoidPointer(p, NVSDK_NGX_DLSSG_Parameter_CameraViewToClip, viewToClip);
    NVSDK_NGX_Parameter_SetVoidPointer(p, NVSDK_NGX_DLSSG_Parameter_ClipToCameraView, clipToView);
    NVSDK_NGX_Parameter_SetVoidPointer(p, NVSDK_NGX_DLSSG_Parameter_ClipToLensClip, ident);
    NVSDK_NGX_Parameter_SetVoidPointer(p, NVSDK_NGX_DLSSG_Parameter_ClipToPrevClip, ident);
    NVSDK_NGX_Parameter_SetVoidPointer(p, NVSDK_NGX_DLSSG_Parameter_PrevClipToClip, ident);
    NVSDK_NGX_Parameter_SetF(p, NVSDK_NGX_DLSSG_Parameter_JitterOffsetX, 0.f);
    NVSDK_NGX_Parameter_SetF(p, NVSDK_NGX_DLSSG_Parameter_JitterOffsetY, 0.f);
    NVSDK_NGX_Parameter_SetF(p, NVSDK_NGX_DLSSG_Parameter_MvecScaleX, 1.f);   // MV ya en píxeles
    NVSDK_NGX_Parameter_SetF(p, NVSDK_NGX_DLSSG_Parameter_MvecScaleY, 1.f);
    NVSDK_NGX_Parameter_SetF(p, NVSDK_NGX_DLSSG_Parameter_CameraPinholeOffsetX, 0.f);
    NVSDK_NGX_Parameter_SetF(p, NVSDK_NGX_DLSSG_Parameter_CameraPinholeOffsetY, 0.f);
    NVSDK_NGX_Parameter_SetF(p, NVSDK_NGX_DLSSG_Parameter_CameraPosX, 0.f);
    NVSDK_NGX_Parameter_SetF(p, NVSDK_NGX_DLSSG_Parameter_CameraPosY, 0.f);
    NVSDK_NGX_Parameter_SetF(p, NVSDK_NGX_DLSSG_Parameter_CameraPosZ, 0.f);
    NVSDK_NGX_Parameter_SetF(p, NVSDK_NGX_DLSSG_Parameter_CameraUpX, 0.f);
    NVSDK_NGX_Parameter_SetF(p, NVSDK_NGX_DLSSG_Parameter_CameraUpY, 1.f);
    NVSDK_NGX_Parameter_SetF(p, NVSDK_NGX_DLSSG_Parameter_CameraUpZ, 0.f);
    NVSDK_NGX_Parameter_SetF(p, NVSDK_NGX_DLSSG_Parameter_CameraRightX, 1.f);
    NVSDK_NGX_Parameter_SetF(p, NVSDK_NGX_DLSSG_Parameter_CameraRightY, 0.f);
    NVSDK_NGX_Parameter_SetF(p, NVSDK_NGX_DLSSG_Parameter_CameraRightZ, 0.f);
    NVSDK_NGX_Parameter_SetF(p, NVSDK_NGX_DLSSG_Parameter_CameraFwdX, 0.f);
    NVSDK_NGX_Parameter_SetF(p, NVSDK_NGX_DLSSG_Parameter_CameraFwdY, 0.f);
    NVSDK_NGX_Parameter_SetF(p, NVSDK_NGX_DLSSG_Parameter_CameraFwdZ, 1.f);
    NVSDK_NGX_Parameter_SetF(p, NVSDK_NGX_DLSSG_Parameter_CameraNear, 0.1f);
    NVSDK_NGX_Parameter_SetF(p, NVSDK_NGX_DLSSG_Parameter_CameraFar, 1000.f);
    NVSDK_NGX_Parameter_SetF(p, NVSDK_NGX_DLSSG_Parameter_CameraFOV, 1.5707964f);
    NVSDK_NGX_Parameter_SetF(p, NVSDK_NGX_DLSSG_Parameter_CameraAspectRatio, (float)r.outW / (float)r.outH);
    NVSDK_NGX_Parameter_SetUI(p, NVSDK_NGX_DLSSG_Parameter_ColorBuffersHDR, 0);
    NVSDK_NGX_Parameter_SetUI(p, NVSDK_NGX_DLSSG_Parameter_DepthInverted, 0);
    NVSDK_NGX_Parameter_SetUI(p, NVSDK_NGX_DLSSG_Parameter_CameraMotionIncluded, 1);
    NVSDK_NGX_Parameter_SetUI(p, NVSDK_NGX_DLSSG_Parameter_Reset, reset ? 1 : 0);
    NVSDK_NGX_Parameter_SetUI(p, NVSDK_NGX_DLSSG_Parameter_NotRenderingGameFrames, 0);
    NVSDK_NGX_Parameter_SetUI(p, NVSDK_NGX_DLSSG_Parameter_OrthoProjection, 0);
    NVSDK_NGX_Parameter_SetUI(p, NVSDK_NGX_DLSSG_Parameter_MvecDilated, 0);
    tsBegin(r, cmd);
    NVSDK_NGX_Result er = NVSDK_NGX_VULKAN_EvaluateFeature_C(cmd, r.h, p, nullptr);
    tsEnd(r, cmd);
    pf.mark("ngx");
    fprintf(stderr, "[nvg_ngx_probe] EvaluateFeature(DLSS FG) shift %d->%d frame %u/%u reset %d -> 0x%08x\n",
            prev_shift_px, cur_shift_px, multi_frame_index, multi_frame_count, reset, (unsigned)er);
    if (NVSDK_NGX_FAILED(er)) { r.recorded = false; return (int)er; }
    recordReadback(cmd, r);
    pf.mark("readback");
    pf.done("FG", reuse);
    return (int)er;
}

API int nvg_ngx_probe_fg_stats(nvg_ngx_probe_stats *out) { return computeStats(K_FG, g.run[K_FG], out); }

API int nvg_ngx_probe_fg_release(void) { return releaseRun(K_FG, "DLSS FG"); }

// =========================================================================================== v3 (NVGMetal MetalFX)

namespace {
pthread_mutex_t mfxMu = PTHREAD_MUTEX_INITIALIZER;
struct MfxLock { MfxLock() { pthread_mutex_lock(&mfxMu); } ~MfxLock() { pthread_mutex_unlock(&mfxMu); } };
struct MfxFeature { NVSDK_NGX_Handle *h = nullptr; NVSDK_NGX_Parameter *params = nullptr; nvg_ngx_create c; bool fg = false; };

NVSDK_NGX_Resource_VK mfxRes(const nvg_ngx_res &r, bool rw) {
    VkImageSubresourceRange rng = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (r.format == VK_FORMAT_D32_SFLOAT || r.format == VK_FORMAT_D16_UNORM || r.format == VK_FORMAT_X8_D24_UNORM_PACK32 ||
        r.format == VK_FORMAT_D24_UNORM_S8_UINT || r.format == VK_FORMAT_D32_SFLOAT_S8_UINT)
        rng.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;   // the view of a depth image is of its depth aspect
    return NVSDK_NGX_Create_ImageView_Resource_VK(r.view, r.image, rng, r.format, r.width, r.height, rw);
}
// DLSS-D's optimal settings: the same steps as the SDK's NGX_DLSSD_GET_OPTIMAL_SETTINGS (CUDA/D3D helpers), with the
// DLSS-D callback; the Vulkan helpers do not have it.
NVSDK_NGX_Result rrOptimal(NVSDK_NGX_Parameter *p, unsigned w, unsigned h, int pq, unsigned *ow, unsigned *oh,
                           unsigned *mxw, unsigned *mxh, unsigned *mnw, unsigned *mnh) {
    void *cb = nullptr;
    NVSDK_NGX_Parameter_GetVoidPointer(p, NVSDK_NGX_Parameter_DLSSDOptimalSettingsCallback, &cb);
    if (!cb) return NVSDK_NGX_Result_FAIL_OutOfDate;
    NVSDK_NGX_Parameter_SetUI(p, NVSDK_NGX_Parameter_Width, w);
    NVSDK_NGX_Parameter_SetUI(p, NVSDK_NGX_Parameter_Height, h);
    NVSDK_NGX_Parameter_SetI(p, NVSDK_NGX_Parameter_PerfQualityValue, pq);
    NVSDK_NGX_Parameter_SetI(p, NVSDK_NGX_Parameter_RTXValue, false);
    NVSDK_NGX_Result r = ((PFN_NVSDK_NGX_DLSS_GetOptimalSettingsCallback)cb)(p);
    if (NVSDK_NGX_FAILED(r)) return r;
    NVSDK_NGX_Parameter_GetUI(p, NVSDK_NGX_Parameter_OutWidth, ow);
    NVSDK_NGX_Parameter_GetUI(p, NVSDK_NGX_Parameter_OutHeight, oh);
    *mxw = *mnw = *ow; *mxh = *mnh = *oh;
    NVSDK_NGX_Parameter_GetUI(p, NVSDK_NGX_Parameter_DLSS_Get_Dynamic_Max_Render_Width, mxw);
    NVSDK_NGX_Parameter_GetUI(p, NVSDK_NGX_Parameter_DLSS_Get_Dynamic_Max_Render_Height, mxh);
    NVSDK_NGX_Parameter_GetUI(p, NVSDK_NGX_Parameter_DLSS_Get_Dynamic_Min_Render_Width, mnw);
    NVSDK_NGX_Parameter_GetUI(p, NVSDK_NGX_Parameter_DLSS_Get_Dynamic_Min_Render_Height, mnh);
    return r;
}
} // namespace

API int nvg_ngx_probe_mfx_available(int *sr, int *rr) {
    MfxLock l;
    if (!g.inited) return (int)NVSDK_NGX_Result_FAIL_NotInitialized;
    NVSDK_NGX_Result r0 = ensureCaps();
    if (NVSDK_NGX_FAILED(r0)) return (int)r0;
    int a = 0, ir = 0;
    if (sr) {
        NVSDK_NGX_Parameter_GetI(g.caps, NVSDK_NGX_Parameter_SuperSampling_Available, &a);
        NVSDK_NGX_Parameter_GetI(g.caps, NVSDK_NGX_Parameter_SuperSampling_FeatureInitResult, &ir);
        *sr = a == 1 && NVSDK_NGX_SUCCEED((NVSDK_NGX_Result)ir);
    }
    if (rr) {
        a = 0; ir = 0;
        NVSDK_NGX_Parameter_GetI(g.caps, NVSDK_NGX_Parameter_SuperSamplingDenoising_Available, &a);
        NVSDK_NGX_Parameter_GetI(g.caps, NVSDK_NGX_Parameter_SuperSamplingDenoising_FeatureInitResult, &ir);
        *rr = a == 1 && NVSDK_NGX_SUCCEED((NVSDK_NGX_Result)ir);
    }
    return 0;
}

API int nvg_ngx_probe_mfx_optimal(int rr, unsigned out_w, unsigned out_h, int pq, unsigned *opt_w, unsigned *opt_h,
                                  unsigned *min_w, unsigned *min_h, unsigned *max_w, unsigned *max_h) {
    MfxLock l;
    if (!g.inited) return (int)NVSDK_NGX_Result_FAIL_NotInitialized;
    NVSDK_NGX_Result r0 = ensureCaps();
    if (NVSDK_NGX_FAILED(r0)) return (int)r0;
    unsigned ow = 0, oh = 0, mxw = 0, mxh = 0, mnw = 0, mnh = 0; float sharp = 0.f;
    NVSDK_NGX_Result r = rr ? rrOptimal(g.caps, out_w, out_h, pq, &ow, &oh, &mxw, &mxh, &mnw, &mnh)
                            : NGX_DLSS_GET_OPTIMAL_SETTINGS(g.caps, out_w, out_h, (NVSDK_NGX_PerfQuality_Value)pq,
                                                            &ow, &oh, &mxw, &mxh, &mnw, &mnh, &sharp);
    if (opt_w) *opt_w = ow;
    if (opt_h) *opt_h = oh;
    if (min_w) *min_w = mnw;
    if (min_h) *min_h = mnh;
    if (max_w) *max_w = mxw;
    if (max_h) *max_h = mxh;
    return (int)r;
}

API int nvg_ngx_probe_mfx_create(VkCommandBuffer cmd, const nvg_ngx_create *c, void **feature) {
    MfxLock l;
    if (!feature || !c) return (int)NVSDK_NGX_Result_FAIL_InvalidParameter;
    *feature = nullptr;
    if (!g.inited) return (int)NVSDK_NGX_Result_FAIL_NotInitialized;
    if (!validDims(c->in_w, c->in_h, c->out_w, c->out_h, c->perf_quality)) return (int)NVSDK_NGX_Result_FAIL_InvalidParameter;
    MfxFeature *f = new (std::nothrow) MfxFeature;
    if (!f) return (int)NVSDK_NGX_Result_FAIL_OutOfGPUMemory;
    f->c = *c;
    NVSDK_NGX_Result r = NVSDK_NGX_VULKAN_AllocateParameters(&f->params);
    if (NVSDK_NGX_FAILED(r)) { delete f; return (int)r; }
    if (c->rr) {
        NVSDK_NGX_DLSSD_Create_Params cp;
        memset(&cp, 0, sizeof(cp));
        cp.InDenoiseMode = (NVSDK_NGX_DLSS_Denoise_Mode)c->denoise_mode;
        cp.InRoughnessMode = (NVSDK_NGX_DLSS_Roughness_Mode)c->roughness_mode;
        cp.InUseHWDepth = (NVSDK_NGX_DLSS_Depth_Type)c->depth_type;
        cp.InWidth = c->in_w; cp.InHeight = c->in_h; cp.InTargetWidth = c->out_w; cp.InTargetHeight = c->out_h;
        cp.InPerfQualityValue = (NVSDK_NGX_PerfQuality_Value)c->perf_quality;
        cp.InFeatureCreateFlags = c->flags;
        cp.InEnableOutputSubrects = false;
        r = NGX_VULKAN_CREATE_DLSSD_EXT1(g.dev, cmd, 1, 1, &f->h, f->params, &cp);
    } else {
        NVSDK_NGX_DLSS_Create_Params cp;
        memset(&cp, 0, sizeof(cp));
        cp.Feature.InWidth = c->in_w; cp.Feature.InHeight = c->in_h;
        cp.Feature.InTargetWidth = c->out_w; cp.Feature.InTargetHeight = c->out_h;
        cp.Feature.InPerfQualityValue = (NVSDK_NGX_PerfQuality_Value)c->perf_quality;
        cp.InFeatureCreateFlags = c->flags;
        r = NGX_VULKAN_CREATE_DLSS_EXT1(g.dev, cmd, 1, 1, &f->h, f->params, &cp);
    }
    fprintf(stderr, "[nvg_ngx_probe] mfx create %s %ux%u -> %ux%u pq %d flags 0x%x -> 0x%08x\n", c->rr ? "RR" : "SR",
            c->in_w, c->in_h, c->out_w, c->out_h, c->perf_quality, (unsigned)c->flags, (unsigned)r);
    if (NVSDK_NGX_FAILED(r)) { NVSDK_NGX_VULKAN_DestroyParameters(f->params); delete f; return (int)r; }
    *feature = f;
    return (int)r;
}

API int nvg_ngx_probe_mfx_evaluate(VkCommandBuffer cmd, void *feature, const nvg_ngx_eval *e) {
    MfxLock l;
    MfxFeature *f = (MfxFeature *)feature;
    if (!f || f->fg || !f->h || !e || !e->color.image || !e->motion.image || !e->depth.image || !e->output.image)
        return (int)NVSDK_NGX_Result_FAIL_InvalidParameter;
    NVSDK_NGX_Resource_VK color = mfxRes(e->color, false), depth = mfxRes(e->depth, false), mv = mfxRes(e->motion, false);
    NVSDK_NGX_Resource_VK out = mfxRes(e->output, true), expo = mfxRes(e->exposure, false), bias = mfxRes(e->bias, false);
    NVSDK_NGX_Result r;
    if (f->c.rr) {
        if (!e->normals.image || !e->diffuse_albedo.image || !e->specular_albedo.image || !e->roughness.image)
            return (int)NVSDK_NGX_Result_FAIL_InvalidParameter;
        NVSDK_NGX_Resource_VK nrm = mfxRes(e->normals, false), dif = mfxRes(e->diffuse_albedo, false);
        NVSDK_NGX_Resource_VK spe = mfxRes(e->specular_albedo, false), rou = mfxRes(e->roughness, false);
        NVSDK_NGX_Resource_VK hit = mfxRes(e->specular_hit_distance, false);
        float w2v[16], v2c[16];
        memcpy(w2v, e->world_to_view, sizeof w2v); memcpy(v2c, e->view_to_clip, sizeof v2c);
        NVSDK_NGX_VK_DLSSD_Eval_Params ep;
        memset(&ep, 0, sizeof(ep));
        ep.pInColor = &color; ep.pInOutput = &out; ep.pInDepth = &depth; ep.pInMotionVectors = &mv;
        ep.pInNormals = &nrm; ep.pInDiffuseAlbedo = &dif; ep.pInSpecularAlbedo = &spe; ep.pInRoughness = &rou;
        if (e->specular_hit_distance.image) ep.pInSpecularHitDistance = &hit;
        if (e->exposure.image) ep.pInExposureTexture = &expo;
        if (e->bias.image) ep.pInBiasCurrentColorMask = &bias;
        ep.pInWorldToViewMatrix = w2v; ep.pInViewToClipMatrix = v2c;
        ep.InJitterOffsetX = e->jitter_x; ep.InJitterOffsetY = e->jitter_y;
        ep.InRenderSubrectDimensions.Width = e->subrect_w; ep.InRenderSubrectDimensions.Height = e->subrect_h;
        ep.InReset = e->reset; ep.InMVScaleX = e->mv_scale_x; ep.InMVScaleY = e->mv_scale_y;
        ep.InPreExposure = e->pre_exposure; ep.InExposureScale = e->exposure_scale;
        ep.InFrameTimeDeltaInMsec = e->frame_time_ms;
        r = NGX_VULKAN_EVALUATE_DLSSD_EXT(cmd, f->h, f->params, &ep);
    } else {
        NVSDK_NGX_VK_DLSS_Eval_Params ep;
        memset(&ep, 0, sizeof(ep));
        ep.Feature.pInColor = &color; ep.Feature.pInOutput = &out; ep.pInDepth = &depth; ep.pInMotionVectors = &mv;
        if (e->exposure.image) ep.pInExposureTexture = &expo;
        if (e->bias.image) ep.pInBiasCurrentColorMask = &bias;
        ep.InJitterOffsetX = e->jitter_x; ep.InJitterOffsetY = e->jitter_y;
        ep.InRenderSubrectDimensions.Width = e->subrect_w; ep.InRenderSubrectDimensions.Height = e->subrect_h;
        ep.InReset = e->reset; ep.InMVScaleX = e->mv_scale_x; ep.InMVScaleY = e->mv_scale_y;
        ep.InPreExposure = e->pre_exposure; ep.InExposureScale = e->exposure_scale;
        r = NGX_VULKAN_EVALUATE_DLSS_EXT(cmd, f->h, f->params, &ep);
    }
    if (NVSDK_NGX_FAILED(r)) fprintf(stderr, "[nvg_ngx_probe] mfx evaluate %s -> 0x%08x\n", f->c.rr ? "RR" : "SR", (unsigned)r);
    return (int)r;
}

API int nvg_ngx_probe_mfx_release(void *feature) {
    MfxLock l;
    MfxFeature *f = (MfxFeature *)feature;
    if (!f) return (int)NVSDK_NGX_Result_FAIL_InvalidParameter;
    NVSDK_NGX_Result r = f->h ? NVSDK_NGX_VULKAN_ReleaseFeature(f->h) : NVSDK_NGX_Result_Success;
    if (f->params) NVSDK_NGX_VULKAN_DestroyParameters(f->params);
    delete f;
    return (int)r;
}

// ---- v5: DLSS Frame Generation on the app's images --------------------------------------------------------------------
API int nvg_ngx_probe_mfx_fg_available(unsigned *multi_max) {
    int a = 0; unsigned m = 0;
    int r = nvg_ngx_probe_fg_caps(&a, nullptr, nullptr, nullptr, &m);
    if (multi_max) *multi_max = m ? m : 1;
    return r == (int)NVSDK_NGX_Result_Success && a == 1;
}

API int nvg_ngx_probe_mfx_fg_create(VkCommandBuffer cmd, const nvg_ngx_fg_create *c, void **feature) {
    MfxLock l;
    if (!feature || !c || !c->w || !c->h || !c->in_w || !c->in_h) return (int)NVSDK_NGX_Result_FAIL_InvalidParameter;
    *feature = nullptr;
    if (!g.inited) return (int)NVSDK_NGX_Result_FAIL_NotInitialized;
    MfxFeature *f = new (std::nothrow) MfxFeature;
    if (!f) return (int)NVSDK_NGX_Result_FAIL_OutOfGPUMemory;
    f->fg = true;
    NVSDK_NGX_Result r = NVSDK_NGX_VULKAN_AllocateParameters(&f->params);
    if (NVSDK_NGX_FAILED(r)) { delete f; return (int)r; }
    NVSDK_NGX_Parameter *p = f->params;
    NVSDK_NGX_Parameter_SetUI(p, NVSDK_NGX_Parameter_CreationNodeMask, 1);
    NVSDK_NGX_Parameter_SetUI(p, NVSDK_NGX_Parameter_VisibilityNodeMask, 1);
    NVSDK_NGX_Parameter_SetUI(p, NVSDK_NGX_Parameter_Width, c->w);
    NVSDK_NGX_Parameter_SetUI(p, NVSDK_NGX_Parameter_Height, c->h);
    NVSDK_NGX_Parameter_SetUI(p, NVSDK_NGX_DLSSG_Parameter_Width, c->w);
    NVSDK_NGX_Parameter_SetUI(p, NVSDK_NGX_DLSSG_Parameter_Height, c->h);
    NVSDK_NGX_Parameter_SetUI(p, NVSDK_NGX_DLSSG_Parameter_InternalWidth, c->in_w);
    NVSDK_NGX_Parameter_SetUI(p, NVSDK_NGX_DLSSG_Parameter_InternalHeight, c->in_h);
    NVSDK_NGX_Parameter_SetUI(p, NVSDK_NGX_DLSSG_Parameter_BackbufferFormat, (unsigned)c->format);
    NVSDK_NGX_Parameter_SetUI(p, NVSDK_NGX_DLSSG_Parameter_ColorBuffersHDR, c->hdr ? 1 : 0);
    NVSDK_NGX_Parameter_SetUI(p, NVSDK_NGX_DLSSG_Parameter_DepthInverted, c->depth_inverted ? 1 : 0);
    r = NVSDK_NGX_VULKAN_CreateFeature1(g.dev, cmd, NVSDK_NGX_Feature_FrameGeneration, p, &f->h);
    fprintf(stderr, "[nvg_ngx_probe] mfx create FG %ux%u (depth/mv %ux%u) format %u -> 0x%08x\n", c->w, c->h, c->in_w, c->in_h,
            c->format, (unsigned)r);
    if (NVSDK_NGX_FAILED(r)) { NVSDK_NGX_VULKAN_DestroyParameters(p); delete f; return (int)r; }
    *feature = f;
    return (int)r;
}

API int nvg_ngx_probe_mfx_fg_evaluate(VkCommandBuffer cmd, void *feature, const nvg_ngx_fg_eval *e) {
    MfxLock l;
    MfxFeature *f = (MfxFeature *)feature;
    if (!f || !f->fg || !f->h || !e || !e->color.image || !e->motion.image || !e->depth.image || !e->output.image ||
        !e->multi_count || !e->multi_index || e->multi_index > e->multi_count)
        return (int)NVSDK_NGX_Result_FAIL_InvalidParameter;
    NVSDK_NGX_Resource_VK color = mfxRes(e->color, false), depth = mfxRes(e->depth, false), mv = mfxRes(e->motion, false);
    NVSDK_NGX_Resource_VK out = mfxRes(e->output, true), ui = mfxRes(e->ui, false);
    float v2c[16], c2v[16], c2p[16], p2c[16], ident[16];
    memcpy(v2c, e->view_to_clip, sizeof v2c); memcpy(c2v, e->clip_to_view, sizeof c2v);
    memcpy(c2p, e->clip_to_prev, sizeof c2p); memcpy(p2c, e->prev_to_clip, sizeof p2c);
    identity(ident);
    NVSDK_NGX_Parameter *p = f->params;
    auto ptr = [p](const char *n, void *v) { NVSDK_NGX_Parameter_SetVoidPointer(p, n, v); };
    auto flt = [p](const char *n, float v) { NVSDK_NGX_Parameter_SetF(p, n, v); };
    auto num = [p](const char *n, unsigned v) { NVSDK_NGX_Parameter_SetUI(p, n, v); };
    ptr(NVSDK_NGX_DLSSG_Parameter_Backbuffer, &color); ptr(NVSDK_NGX_DLSSG_Parameter_MVecs, &mv);
    ptr(NVSDK_NGX_DLSSG_Parameter_Depth, &depth); ptr(NVSDK_NGX_DLSSG_Parameter_OutputInterpolated, &out);
    ptr(NVSDK_NGX_DLSSG_Parameter_UI, e->ui.image ? &ui : nullptr);
    ptr(NVSDK_NGX_DLSSG_Parameter_HUDLess, nullptr); ptr(NVSDK_NGX_DLSSG_Parameter_UIAlpha, nullptr);
    ptr(NVSDK_NGX_DLSSG_Parameter_BidirectionalDistortionField, nullptr);
    ptr(NVSDK_NGX_DLSSG_Parameter_OutputReal, nullptr); ptr(NVSDK_NGX_DLSSG_Parameter_OutputDisableInterpolation, nullptr);
    ptr(NVSDK_NGX_DLSSG_Parameter_CameraViewToClip, v2c); ptr(NVSDK_NGX_DLSSG_Parameter_ClipToCameraView, c2v);
    ptr(NVSDK_NGX_DLSSG_Parameter_ClipToLensClip, ident);
    ptr(NVSDK_NGX_DLSSG_Parameter_ClipToPrevClip, c2p); ptr(NVSDK_NGX_DLSSG_Parameter_PrevClipToClip, p2c);
    num(NVSDK_NGX_DLSSG_Parameter_MultiFrameCount, e->multi_count); num(NVSDK_NGX_DLSSG_Parameter_MultiFrameIndex, e->multi_index);
    NVSDK_NGX_Parameter_SetULL(p, NVSDK_NGX_DLSSG_Parameter_BackbufferFrameID, e->frame_id);
    flt(NVSDK_NGX_DLSSG_Parameter_JitterOffsetX, e->jitter_x); flt(NVSDK_NGX_DLSSG_Parameter_JitterOffsetY, e->jitter_y);
    flt(NVSDK_NGX_DLSSG_Parameter_MvecScaleX, e->mv_scale_x); flt(NVSDK_NGX_DLSSG_Parameter_MvecScaleY, e->mv_scale_y);
    flt(NVSDK_NGX_DLSSG_Parameter_CameraPinholeOffsetX, 0.f); flt(NVSDK_NGX_DLSSG_Parameter_CameraPinholeOffsetY, 0.f);
    flt(NVSDK_NGX_DLSSG_Parameter_CameraPosX, e->cam_pos[0]); flt(NVSDK_NGX_DLSSG_Parameter_CameraPosY, e->cam_pos[1]);
    flt(NVSDK_NGX_DLSSG_Parameter_CameraPosZ, e->cam_pos[2]);
    flt(NVSDK_NGX_DLSSG_Parameter_CameraUpX, e->cam_up[0]); flt(NVSDK_NGX_DLSSG_Parameter_CameraUpY, e->cam_up[1]);
    flt(NVSDK_NGX_DLSSG_Parameter_CameraUpZ, e->cam_up[2]);
    flt(NVSDK_NGX_DLSSG_Parameter_CameraRightX, e->cam_right[0]); flt(NVSDK_NGX_DLSSG_Parameter_CameraRightY, e->cam_right[1]);
    flt(NVSDK_NGX_DLSSG_Parameter_CameraRightZ, e->cam_right[2]);
    flt(NVSDK_NGX_DLSSG_Parameter_CameraFwdX, e->cam_fwd[0]); flt(NVSDK_NGX_DLSSG_Parameter_CameraFwdY, e->cam_fwd[1]);
    flt(NVSDK_NGX_DLSSG_Parameter_CameraFwdZ, e->cam_fwd[2]);
    flt(NVSDK_NGX_DLSSG_Parameter_CameraNear, e->near_z); flt(NVSDK_NGX_DLSSG_Parameter_CameraFar, e->far_z);
    flt(NVSDK_NGX_DLSSG_Parameter_CameraFOV, e->fov_y); flt(NVSDK_NGX_DLSSG_Parameter_CameraAspectRatio, e->aspect);
    num(NVSDK_NGX_DLSSG_Parameter_ColorBuffersHDR, e->hdr ? 1 : 0);
    num(NVSDK_NGX_DLSSG_Parameter_DepthInverted, e->depth_inverted ? 1 : 0);
    num(NVSDK_NGX_DLSSG_Parameter_CameraMotionIncluded, e->camera_motion_included ? 1 : 0);
    num(NVSDK_NGX_DLSSG_Parameter_Reset, e->reset ? 1 : 0);
    num(NVSDK_NGX_DLSSG_Parameter_NotRenderingGameFrames, 0);
    num(NVSDK_NGX_DLSSG_Parameter_OrthoProjection, 0);
    num(NVSDK_NGX_DLSSG_Parameter_MvecDilated, 0);
    NVSDK_NGX_Result r = NVSDK_NGX_VULKAN_EvaluateFeature_C(cmd, f->h, p, nullptr);
    if (NVSDK_NGX_FAILED(r)) fprintf(stderr, "[nvg_ngx_probe] mfx evaluate FG -> 0x%08x\n", (unsigned)r);
    return (int)r;
}
