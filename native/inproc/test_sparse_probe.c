/* Sparse resources probe for the NVGMetal design (ASTC, sparse and tile memory; 2508c38b:docs/historico/diseno/11-astc-sparse-tile.md).
 * What Metal's sparse heaps and textures need from the proprietary ICD on the RTX 5050, measured instead of assumed.
 *
 *   P1  read only, no device: VkPhysicalDeviceSparseProperties, sparseAddressSpaceSize, and for every format that
 *       backs a Metal pixel format: whether a sparse image of it can be created (2D, 3D, 1-8 samples) and the
 *       sparse block shape (SPARSE_FMT lines). ASTC formats are queried too, to record that they have no features.
 *   P2  a device with sparseBinding + sparseResidency*, no submission: memory requirements and mip tail of the
 *       images Metal would create (SPARSE_REQ lines).
 *   P3  GPU: a 1024x1024 RGBA8 sparse image, three tiles bound with vkQueueBindSparse at NON-ZERO offsets of one
 *       memory pool (Metal's sparse heap is one pool), a copy of a pattern, a read back (bound tiles must hold the
 *       pattern, unbound ones zero: residencyNonResidentStrict), one tile unbound, read back again (zero), rebound
 *       to another page and checked. Bind and copies are ordered by a semaphore, as NVGMetal will split a Metal
 *       command buffer around a resource state encoder.
 *   P4  GPU: 300 tiles of a 4096x4096 image bound in ONE vkQueueBindSparse, each tile to its own 64 KiB allocation
 *       at offset 0, then checked. The ICD sends both as NV00FE_CTRL_CMD_SUBMIT_OPERATIONS on its memory mapper
 *       (window 2, 2026-12-04: refused by vfd then; admitted per operation since). A refusal is reported with its
 *       VkResult; the NVG_MAPPER_* lines of the log say which operation and why.
 *   P5  GPU: NVGMetal's own sparse logic (metal/core/nvg_sparse.c) drives the binds. A 512x512 RGBA8 sparse texture
 *       with its full mip chain in one heap: the layout is the driver's (granularity, mip tail), nvg-core turns Metal
 *       tile regions of levels 0-2 and one region of a tail level into image binds plus one opaque mip-tail bind,
 *       sent in one vkQueueBindSparse. Every level is filled and read back: mapped tiles and the tail hold the
 *       pattern, the rest reads zero. Then one tile and the tail are unmapped through nvg-core and read zero, and
 *       nvg-core's release unbinds the rest before the heap is freed.
 * A refused bind stops the GPU phases: run P3, P4 and P5 as separate invocations (NVG_PROBE_PHASES=3, 4, then 5).
 * Nothing is reported as supported unless it ran. Exit 0 all passed, 4 refused (honest result), 1 wrong data,
 * 3 GPU state uncertain (objects deliberately not freed), 2 setup failure. NVG_PROBE_PHASES=1234 (default);
 * s145/sparse-probe-run.sh takes the phases as its third argument. */
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "nvg_core.h"

typedef PFN_vkVoidFunction (*PFN_icd_gipa)(VkInstance, const char *);
static PFN_icd_gipa gipa;
static VkInstance inst;
static VkPhysicalDevice pd;
static PFN_vkGetDeviceProcAddr gdpa;
static VkPhysicalDeviceMemoryProperties mp;
static uint32_t fam = UINT32_MAX;
static const char *phases = "1234";
static int want(char p) { return strchr(phases, p) != NULL; }
static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
#define I(name) PFN_##name name = (PFN_##name)gipa(inst, #name); if (!name) { printf("SPARSE_PROBE FAIL missing %s\n", #name); return 2; }
#define D(name) PFN_##name name = (PFN_##name)gdpa(dev, #name); if (!name) { printf("SPARSE_PROBE FAIL missing %s\n", #name); return 2; }
#define UNCERTAIN(...) do { printf("SPARSE_PROBE UNCERTAIN " __VA_ARGS__); printf("\n"); fflush(stdout); _exit(3); } while (0)

/* Formats behind Metal pixel formats a sparse texture can use (color, depth, block compressed), plus ASTC. */
static const struct { VkFormat f; const char *name; int depth; } formats[] = {
    { VK_FORMAT_R8_UNORM, "R8Unorm", 0 }, { VK_FORMAT_R8G8_UNORM, "RG8Unorm", 0 }, { VK_FORMAT_R8G8B8A8_UNORM, "RGBA8Unorm", 0 },
    { VK_FORMAT_R8G8B8A8_SRGB, "RGBA8Unorm_sRGB", 0 }, { VK_FORMAT_B8G8R8A8_UNORM, "BGRA8Unorm", 0 },
    { VK_FORMAT_A2B10G10R10_UNORM_PACK32, "RGB10A2Unorm", 0 }, { VK_FORMAT_R16_SFLOAT, "R16Float", 0 },
    { VK_FORMAT_R16G16B16A16_SFLOAT, "RGBA16Float", 0 }, { VK_FORMAT_R32_SFLOAT, "R32Float", 0 },
    { VK_FORMAT_R32G32_SFLOAT, "RG32Float", 0 }, { VK_FORMAT_R32G32B32A32_SFLOAT, "RGBA32Float", 0 },
    { VK_FORMAT_BC1_RGBA_UNORM_BLOCK, "BC1_RGBA", 0 }, { VK_FORMAT_BC3_UNORM_BLOCK, "BC3_RGBA", 0 },
    { VK_FORMAT_BC4_UNORM_BLOCK, "BC4_RUnorm", 0 }, { VK_FORMAT_BC5_UNORM_BLOCK, "BC5_RGUnorm", 0 },
    { VK_FORMAT_BC6H_UFLOAT_BLOCK, "BC6H_RGBUfloat", 0 }, { VK_FORMAT_BC7_UNORM_BLOCK, "BC7_RGBAUnorm", 0 },
    { VK_FORMAT_D16_UNORM, "Depth16Unorm", 1 }, { VK_FORMAT_D32_SFLOAT, "Depth32Float", 1 },
    { VK_FORMAT_D32_SFLOAT_S8_UINT, "Depth32Float_Stencil8", 1 },
    { VK_FORMAT_ASTC_4x4_UNORM_BLOCK, "ASTC_4x4_LDR", 0 }, { VK_FORMAT_ASTC_8x8_SRGB_BLOCK, "ASTC_8x8_sRGB", 0 },
    { VK_FORMAT_ASTC_12x12_UNORM_BLOCK, "ASTC_12x12_LDR", 0 },
};
static const VkImageUsageFlags BASE_USAGE = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
static int keep_objects;
static int strict_zero;    /* residencyNonResidentStrict: only then must an unbound tile read zero */   /* a refused bind leaves the bindings unknown: no teardown, the process exit releases them */
static const VkImageCreateFlags SPARSE = VK_IMAGE_CREATE_SPARSE_BINDING_BIT | VK_IMAGE_CREATE_SPARSE_RESIDENCY_BIT;

/* ---------------- P1 ---------------- */
static int phase1(void) {
    I(vkGetPhysicalDeviceProperties) I(vkGetPhysicalDeviceFormatProperties) I(vkGetPhysicalDeviceImageFormatProperties)
    I(vkGetPhysicalDeviceSparseImageFormatProperties)
    VkPhysicalDeviceProperties p; vkGetPhysicalDeviceProperties(pd, &p);
    const VkPhysicalDeviceSparseProperties *s = &p.sparseProperties;
    printf("SPARSE_PROPS standard2D=%u standard2DMS=%u standard3D=%u alignedMipSize=%u nonResidentStrict=%u addressSpace=%llu\n",
           s->residencyStandard2DBlockShape, s->residencyStandard2DMultisampleBlockShape, s->residencyStandard3DBlockShape,
           s->residencyAlignedMipSize, s->residencyNonResidentStrict, (unsigned long long)p.limits.sparseAddressSpaceSize);
    for (size_t i = 0; i < sizeof formats / sizeof formats[0]; i++) {
        VkFormatProperties fp; vkGetPhysicalDeviceFormatProperties(pd, formats[i].f, &fp);
        printf("FORMAT %s vk=%d linear=0x%x optimal=0x%x buffer=0x%x\n", formats[i].name, formats[i].f,
               fp.linearTilingFeatures, fp.optimalTilingFeatures, fp.bufferFeatures);
        struct { VkImageType t; VkSampleCountFlagBits n; const char *tag; } shapes[] = {
            { VK_IMAGE_TYPE_2D, VK_SAMPLE_COUNT_1_BIT, "2D" }, { VK_IMAGE_TYPE_2D, VK_SAMPLE_COUNT_2_BIT, "2Dx2" },
            { VK_IMAGE_TYPE_2D, VK_SAMPLE_COUNT_4_BIT, "2Dx4" }, { VK_IMAGE_TYPE_2D, VK_SAMPLE_COUNT_8_BIT, "2Dx8" },
            { VK_IMAGE_TYPE_3D, VK_SAMPLE_COUNT_1_BIT, "3D" },
        };
        for (size_t k = 0; k < sizeof shapes / sizeof shapes[0]; k++) {
            if (formats[i].depth && shapes[k].t == VK_IMAGE_TYPE_3D) continue;
            VkImageUsageFlags u = BASE_USAGE;
            if (shapes[k].n != VK_SAMPLE_COUNT_1_BIT)
                u |= formats[i].depth ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
            VkImageFormatProperties ifp; memset(&ifp, 0, sizeof ifp);
            VkResult r = vkGetPhysicalDeviceImageFormatProperties(pd, formats[i].f, shapes[k].t, VK_IMAGE_TILING_OPTIMAL, u, SPARSE, &ifp);
            if (r) { printf("SPARSE_FMT %s %s image=%d\n", formats[i].name, shapes[k].tag, r); continue; }
            if (!(ifp.sampleCounts & shapes[k].n)) { printf("SPARSE_FMT %s %s image=0 samples=0x%x (count not offered)\n", formats[i].name, shapes[k].tag, ifp.sampleCounts); continue; }
            uint32_t n = 0; vkGetPhysicalDeviceSparseImageFormatProperties(pd, formats[i].f, shapes[k].t, shapes[k].n, u, VK_IMAGE_TILING_OPTIMAL, &n, NULL);
            VkSparseImageFormatProperties sp[4]; if (n > 4) n = 4;
            vkGetPhysicalDeviceSparseImageFormatProperties(pd, formats[i].f, shapes[k].t, shapes[k].n, u, VK_IMAGE_TILING_OPTIMAL, &n, sp);
            printf("SPARSE_FMT %s %s image=0 maxExtent=%ux%ux%u maxMip=%u maxLayers=%u maxBytes=%llu aspects=%u",
                   formats[i].name, shapes[k].tag, ifp.maxExtent.width, ifp.maxExtent.height, ifp.maxExtent.depth, ifp.maxMipLevels,
                   ifp.maxArrayLayers, (unsigned long long)ifp.maxResourceSize, n);
            for (uint32_t a = 0; a < n; a++)
                printf(" [aspect=0x%x granularity=%ux%ux%u flags=0x%x]", sp[a].aspectMask, sp[a].imageGranularity.width,
                       sp[a].imageGranularity.height, sp[a].imageGranularity.depth, sp[a].flags);
            printf("\n");
        }
    }
    fflush(stdout);
    printf("SPARSE_PROBE P1 DONE\n");
    return 0;
}

/* ---------------- device ---------------- */
static VkDevice dev;
static VkQueue queue;
static int make_device(void) {
    I(vkGetPhysicalDeviceFeatures) I(vkCreateDevice) I(vkGetPhysicalDeviceQueueFamilyProperties)
    VkPhysicalDeviceFeatures have; vkGetPhysicalDeviceFeatures(pd, &have);
    printf("FEATURES sparseBinding=%u residencyBuffer=%u image2D=%u image3D=%u 2S=%u 4S=%u 8S=%u 16S=%u aliased=%u shaderResidency=%u minLod=%u\n",
           have.sparseBinding, have.sparseResidencyBuffer, have.sparseResidencyImage2D, have.sparseResidencyImage3D,
           have.sparseResidency2Samples, have.sparseResidency4Samples, have.sparseResidency8Samples, have.sparseResidency16Samples,
           have.sparseResidencyAliased, have.shaderResourceResidency, have.shaderResourceMinLod);
    if (!have.sparseBinding || !have.sparseResidencyImage2D) { printf("SPARSE_PROBE REFUSED sparse features off\n"); return 4; }
    uint32_t qn = 8; VkQueueFamilyProperties qf[8]; vkGetPhysicalDeviceQueueFamilyProperties(pd, &qn, qf);
    const VkQueueFlags need = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_TRANSFER_BIT | VK_QUEUE_SPARSE_BINDING_BIT;
    for (uint32_t i = 0; i < qn; i++) if ((qf[i].queueFlags & need) == need) { fam = i; break; }
    if (fam == UINT32_MAX) { printf("SPARSE_PROBE REFUSED no graphics+transfer+sparse queue family\n"); return 4; }
    VkPhysicalDeviceFeatures f; memset(&f, 0, sizeof f);
    f.sparseBinding = 1; f.sparseResidencyImage2D = 1;
    f.sparseResidencyImage3D = have.sparseResidencyImage3D; f.sparseResidencyBuffer = have.sparseResidencyBuffer;
    f.sparseResidency4Samples = have.sparseResidency4Samples; f.shaderResourceResidency = have.shaderResourceResidency;
    float prio = 1; VkDeviceQueueCreateInfo qci = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, fam, 1, &prio };
    VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, NULL, 0, 1, &qci, 0, NULL, 0, NULL, &f };
    double t0 = now_ms(); VkResult r = vkCreateDevice(pd, &dci, NULL, &dev);
    printf("vkCreateDevice(sparse, family %u) -> %d in %.1f ms\n", fam, r, now_ms() - t0); fflush(stdout);
    if (r || !dev) { printf("SPARSE_PROBE REFUSED vkCreateDevice %d\n", r); return 4; }
    gdpa = (PFN_vkGetDeviceProcAddr)gipa(inst, "vkGetDeviceProcAddr");
    D(vkGetDeviceQueue) vkGetDeviceQueue(dev, fam, 0, &queue);
    return 0;
}

static uint32_t mem_type(uint32_t bits, VkMemoryPropertyFlags want_f, VkMemoryPropertyFlags avoid) {
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
        if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & want_f) == want_f && !(mp.memoryTypes[i].propertyFlags & avoid)) return i;
    return UINT32_MAX;
}

/* ---------------- P2 ---------------- */
static int phase2(void) {
    D(vkCreateImage) D(vkDestroyImage) D(vkGetImageMemoryRequirements) D(vkGetImageSparseMemoryRequirements)
    struct { const char *tag; VkImageType t; VkFormat f; VkExtent3D e; uint32_t mips; VkSampleCountFlagBits n; VkImageUsageFlags extra; } imgs[] = {
        { "RGBA8_16384_mips", VK_IMAGE_TYPE_2D, VK_FORMAT_R8G8B8A8_UNORM, { 16384, 16384, 1 }, 15, VK_SAMPLE_COUNT_1_BIT, 0 },
        { "RGBA16F_8192_mips", VK_IMAGE_TYPE_2D, VK_FORMAT_R16G16B16A16_SFLOAT, { 8192, 8192, 1 }, 14, VK_SAMPLE_COUNT_1_BIT, 0 },
        { "BC7_8192_mips", VK_IMAGE_TYPE_2D, VK_FORMAT_BC7_UNORM_BLOCK, { 8192, 8192, 1 }, 14, VK_SAMPLE_COUNT_1_BIT, 0 },
        { "BC1_8192_mips", VK_IMAGE_TYPE_2D, VK_FORMAT_BC1_RGBA_UNORM_BLOCK, { 8192, 8192, 1 }, 14, VK_SAMPLE_COUNT_1_BIT, 0 },
        { "RGBA8_3D_512_mips", VK_IMAGE_TYPE_3D, VK_FORMAT_R8G8B8A8_UNORM, { 512, 512, 512 }, 10, VK_SAMPLE_COUNT_1_BIT, 0 },
        { "D32F_4096", VK_IMAGE_TYPE_2D, VK_FORMAT_D32_SFLOAT, { 4096, 4096, 1 }, 1, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT },
        { "RGBA8_4096_x4", VK_IMAGE_TYPE_2D, VK_FORMAT_R8G8B8A8_UNORM, { 4096, 4096, 1 }, 1, VK_SAMPLE_COUNT_4_BIT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT },
    };
    int refused = 0;
    for (size_t i = 0; i < sizeof imgs / sizeof imgs[0]; i++) {
        VkImageCreateInfo ci = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, NULL, SPARSE, imgs[i].t, imgs[i].f, imgs[i].e, imgs[i].mips, 1, imgs[i].n,
                                 VK_IMAGE_TILING_OPTIMAL, BASE_USAGE | imgs[i].extra, VK_SHARING_MODE_EXCLUSIVE, 0, NULL, VK_IMAGE_LAYOUT_UNDEFINED };
        VkImage img; VkResult r = vkCreateImage(dev, &ci, NULL, &img);
        if (r) { printf("SPARSE_REQ %s create=%d\n", imgs[i].tag, r); refused = 1; continue; }
        VkMemoryRequirements mr; vkGetImageMemoryRequirements(dev, img, &mr);
        uint32_t n = 0; vkGetImageSparseMemoryRequirements(dev, img, &n, NULL);
        VkSparseImageMemoryRequirements sr[4]; if (n > 4) n = 4; vkGetImageSparseMemoryRequirements(dev, img, &n, sr);
        printf("SPARSE_REQ %s create=0 size=%llu alignment=%llu typeBits=0x%x aspects=%u", imgs[i].tag, (unsigned long long)mr.size,
               (unsigned long long)mr.alignment, mr.memoryTypeBits, n);
        for (uint32_t a = 0; a < n; a++)
            printf(" [aspect=0x%x granularity=%ux%ux%u flags=0x%x tailFirstLod=%u tailSize=%llu tailOffset=%llu tailStride=%llu]",
                   sr[a].formatProperties.aspectMask, sr[a].formatProperties.imageGranularity.width, sr[a].formatProperties.imageGranularity.height,
                   sr[a].formatProperties.imageGranularity.depth, sr[a].formatProperties.flags, sr[a].imageMipTailFirstLod,
                   (unsigned long long)sr[a].imageMipTailSize, (unsigned long long)sr[a].imageMipTailOffset, (unsigned long long)sr[a].imageMipTailStride);
        printf("\n");
        vkDestroyImage(dev, img, NULL);
    }
    fflush(stdout);
    printf("SPARSE_PROBE P2 %s\n", refused ? "PARTIAL" : "DONE");
    return refused ? 4 : 0;
}

/* ---------------- P3 / P4 shared ---------------- */
struct hostbuf { VkBuffer b; VkDeviceMemory m; uint32_t *map; };
static int make_hostbuf(struct hostbuf *o, VkDeviceSize size, VkBufferUsageFlags usage) {
    D(vkCreateBuffer) D(vkGetBufferMemoryRequirements) D(vkAllocateMemory) D(vkBindBufferMemory) D(vkMapMemory)
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, size, usage, VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
    if (vkCreateBuffer(dev, &bi, NULL, &o->b)) return 2;
    VkMemoryRequirements req; vkGetBufferMemoryRequirements(dev, o->b, &req);
    uint32_t t = mem_type(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 0);
    if (t == UINT32_MAX) return 2;
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, req.size, t };
    void *p;
    if (vkAllocateMemory(dev, &ai, NULL, &o->m) || vkBindBufferMemory(dev, o->b, o->m, 0) || vkMapMemory(dev, o->m, 0, size, 0, &p)) return 2;
    o->map = p; return 0;
}
struct sparse_img { VkImage img; VkDeviceMemory pool; VkDeviceMemory *own; VkExtent3D gran; VkDeviceSize page; uint32_t w, h, tw, th, pages; };
/* separate=0: one pool of `pages` pages (Metal's sparse heap). separate=1: one allocation per page, always bound at
 * offset 0 (what vfd admits today), so P4 measures the number of binds alone. */
static int make_sparse_img(struct sparse_img *s, uint32_t w, uint32_t h, uint32_t pages, int separate) {
    D(vkCreateImage) D(vkGetImageMemoryRequirements) D(vkGetImageSparseMemoryRequirements) D(vkAllocateMemory)
    memset(s, 0, sizeof *s); s->w = w; s->h = h; s->pages = pages;
    VkImageCreateInfo ci = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, NULL, SPARSE, VK_IMAGE_TYPE_2D, VK_FORMAT_R8G8B8A8_UINT, { w, h, 1 }, 1, 1,
                             VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL, BASE_USAGE, VK_SHARING_MODE_EXCLUSIVE, 0, NULL, VK_IMAGE_LAYOUT_UNDEFINED };
    VkResult r = vkCreateImage(dev, &ci, NULL, &s->img);
    if (r) { printf("SPARSE_PROBE REFUSED sparse image %ux%u: %d\n", w, h, r); return 4; }
    VkMemoryRequirements mr; vkGetImageMemoryRequirements(dev, s->img, &mr);
    uint32_t n = 1; VkSparseImageMemoryRequirements sr; vkGetImageSparseMemoryRequirements(dev, s->img, &n, &sr);
    if (n < 1 || !sr.formatProperties.imageGranularity.width) { printf("SPARSE_PROBE FAIL no sparse requirements\n"); return 2; }
    s->gran = sr.formatProperties.imageGranularity; s->page = mr.alignment;
    s->tw = (w + s->gran.width - 1) / s->gran.width; s->th = (h + s->gran.height - 1) / s->gran.height;
    uint32_t t = mem_type(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
    if (t == UINT32_MAX) t = mem_type(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
    if (t == UINT32_MAX) { printf("SPARSE_PROBE FAIL no device-local type in 0x%x\n", mr.memoryTypeBits); return 2; }
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, separate ? s->page : s->page * pages, t };
    if (!separate) {
        if ((r = vkAllocateMemory(dev, &ai, NULL, &s->pool))) { printf("SPARSE_PROBE FAIL pool of %u pages: %d\n", pages, r); return 2; }
    } else {
        s->own = calloc(pages, sizeof *s->own);
        for (uint32_t i = 0; i < pages; i++)
            if ((r = vkAllocateMemory(dev, &ai, NULL, &s->own[i]))) { printf("SPARSE_PROBE FAIL page allocation %u: %d\n", i, r); return 2; }
    }
    printf("sparse image %ux%u RGBA8 granularity=%ux%u page=%llu tiles=%ux%u %s=%u pages (type %u)\n", w, h, s->gran.width,
           s->gran.height, (unsigned long long)s->page, s->tw, s->th, separate ? "separate allocations" : "one pool", pages, t);
    return 0;
}
/* One vkQueueBindSparse: tile (tx[i],ty[i]) -> pool page pg[i] (pg < 0 unbinds). Signals sem; waits fence. */
static VkResult bind_tiles(struct sparse_img *s, uint32_t n, const uint32_t *tx, const uint32_t *ty, const int *pg, VkSemaphore sem, double *ms) {
    PFN_vkQueueBindSparse qbs = (PFN_vkQueueBindSparse)gdpa(dev, "vkQueueBindSparse");
    PFN_vkCreateFence cf = (PFN_vkCreateFence)gdpa(dev, "vkCreateFence");
    PFN_vkWaitForFences wf = (PFN_vkWaitForFences)gdpa(dev, "vkWaitForFences");
    PFN_vkDestroyFence df = (PFN_vkDestroyFence)gdpa(dev, "vkDestroyFence");
    VkSparseImageMemoryBind *b = calloc(n, sizeof *b);
    for (uint32_t i = 0; i < n; i++) {
        b[i].subresource = (VkImageSubresource){ VK_IMAGE_ASPECT_COLOR_BIT, 0, 0 };
        b[i].offset = (VkOffset3D){ (int32_t)(tx[i] * s->gran.width), (int32_t)(ty[i] * s->gran.height), 0 };
        b[i].extent = (VkExtent3D){ s->gran.width, s->gran.height, 1 };
        b[i].memory = pg[i] < 0 ? VK_NULL_HANDLE : s->own ? s->own[pg[i]] : s->pool;
        b[i].memoryOffset = pg[i] < 0 || s->own ? 0 : (VkDeviceSize)pg[i] * s->page;
    }
    VkSparseImageMemoryBindInfo ib = { s->img, n, b };
    VkBindSparseInfo bi = { VK_STRUCTURE_TYPE_BIND_SPARSE_INFO, NULL, 0, NULL, 0, NULL, 0, NULL, 1, &ib, sem ? 1u : 0u, sem ? &sem : NULL };
    VkFenceCreateInfo fci = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VkFence f; VkResult r = cf(dev, &fci, NULL, &f);
    double t0 = now_ms();
    if (!r) r = qbs(queue, 1, &bi, f);
    if (!r) { r = wf(dev, 1, &f, VK_TRUE, 5000000000ull); if (r) UNCERTAIN("bind fence %d", r); }
    *ms = now_ms() - t0;
    df(dev, f, NULL); free(b);
    if (r) keep_objects = 1;
    return r;
}
/* Unbind every tile of the list, then destroy the image and free the pool (Vulkan and vfd both want the pages
 * unmapped before the memory goes away). */
static int teardown(struct sparse_img *s, uint32_t n, const uint32_t *tx, const uint32_t *ty) {
    PFN_vkDestroyImage di = (PFN_vkDestroyImage)gdpa(dev, "vkDestroyImage");
    PFN_vkFreeMemory fm = (PFN_vkFreeMemory)gdpa(dev, "vkFreeMemory");
    int *none = malloc(n * sizeof(int)); for (uint32_t i = 0; i < n; i++) none[i] = -1;
    double ms; VkResult r = bind_tiles(s, n, tx, ty, none, VK_NULL_HANDLE, &ms); free(none);
    printf("teardown: unbind %u tiles -> %d in %.2f ms\n", n, r, ms);
    if (r) return 4;
    di(dev, s->img, NULL);
    if (s->own) { for (uint32_t i = 0; i < s->pages; i++) fm(dev, s->own[i], NULL); free(s->own); } else fm(dev, s->pool, NULL);
    return 0;
}
static void free_hostbuf(struct hostbuf *o) {
    PFN_vkDestroyBuffer db = (PFN_vkDestroyBuffer)gdpa(dev, "vkDestroyBuffer");
    PFN_vkFreeMemory fm = (PFN_vkFreeMemory)gdpa(dev, "vkFreeMemory");
    db(dev, o->b, NULL); fm(dev, o->m, NULL);
}
/* Waits sem, then [copy pattern -> image] and image -> readback. */
static void copy_round(struct sparse_img *s, struct hostbuf *pat, struct hostbuf *rb, int upload, VkSemaphore sem, VkImageLayout *layout, const char *what) {
    PFN_vkCreateCommandPool ccp = (PFN_vkCreateCommandPool)gdpa(dev, "vkCreateCommandPool");
    PFN_vkAllocateCommandBuffers acb = (PFN_vkAllocateCommandBuffers)gdpa(dev, "vkAllocateCommandBuffers");
    PFN_vkBeginCommandBuffer bcb = (PFN_vkBeginCommandBuffer)gdpa(dev, "vkBeginCommandBuffer");
    PFN_vkEndCommandBuffer ecb = (PFN_vkEndCommandBuffer)gdpa(dev, "vkEndCommandBuffer");
    PFN_vkCmdPipelineBarrier pb = (PFN_vkCmdPipelineBarrier)gdpa(dev, "vkCmdPipelineBarrier");
    PFN_vkCmdCopyBufferToImage cbi = (PFN_vkCmdCopyBufferToImage)gdpa(dev, "vkCmdCopyBufferToImage");
    PFN_vkCmdCopyImageToBuffer cib = (PFN_vkCmdCopyImageToBuffer)gdpa(dev, "vkCmdCopyImageToBuffer");
    PFN_vkQueueSubmit qs = (PFN_vkQueueSubmit)gdpa(dev, "vkQueueSubmit");
    PFN_vkCreateFence cf = (PFN_vkCreateFence)gdpa(dev, "vkCreateFence");
    PFN_vkWaitForFences wf = (PFN_vkWaitForFences)gdpa(dev, "vkWaitForFences");
    PFN_vkDestroyFence df = (PFN_vkDestroyFence)gdpa(dev, "vkDestroyFence");
    PFN_vkDestroyCommandPool dcp = (PFN_vkDestroyCommandPool)gdpa(dev, "vkDestroyCommandPool");
    VkCommandPoolCreateInfo cpci = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, 0, fam };
    VkCommandPool pool; if (ccp(dev, &cpci, NULL, &pool)) UNCERTAIN("%s command pool", what);
    VkCommandBufferAllocateInfo cai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, pool, 0, 1 };
    VkCommandBuffer cmd; acb(dev, &cai, &cmd);
    VkCommandBufferBeginInfo cbbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, NULL };
    bcb(cmd, &cbbi);
    VkImageSubresourceRange all = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    VkImageSubresourceLayers l0 = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
    VkBufferImageCopy reg = { 0, 0, 0, l0, { 0, 0, 0 }, { s->w, s->h, 1 } };
    if (upload) {
        VkImageMemoryBarrier b = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                                   *layout, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, s->img, all };
        pb(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b);
        cbi(cmd, pat->b, s->img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &reg);
        *layout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    }
    VkImageMemoryBarrier b2 = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                                *layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, s->img, all };
    pb(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b2);
    *layout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    cib(cmd, s->img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rb->b, 1, &reg);
    VkMemoryBarrier hb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT };
    pb(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &hb, 0, NULL, 0, NULL);
    ecb(cmd);
    VkPipelineStageFlags ws = VK_PIPELINE_STAGE_TRANSFER_BIT;
    VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, 1, &sem, &ws, 1, &cmd, 0, NULL };
    VkFenceCreateInfo fci = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VkFence f; VkResult r = cf(dev, &fci, NULL, &f);
    double t0 = now_ms();
    if (r || (r = qs(queue, 1, &si, f))) UNCERTAIN("%s submit %d", what, r);
    if ((r = wf(dev, 1, &f, VK_TRUE, 5000000000ull))) UNCERTAIN("%s fence %d", what, r);
    printf("%s: semaphore wait + copies -> fence %.2f ms\n", what, now_ms() - t0);
    df(dev, f, NULL); dcp(dev, pool, NULL);
}
static uint32_t pattern(uint32_t x, uint32_t y) { return 0x80000000u | (y << 14) | x; }
/* bound[ty*tw+tx]: 1 must hold the pattern, 0 must read zero, -1 not checked. Returns tiles that failed. */
static uint32_t check(struct sparse_img *s, struct hostbuf *rb, const signed char *bound, const char *what) {
    uint32_t bad = 0, good_bound = 0, good_zero = 0;
    for (uint32_t ty = 0; ty < s->th; ty++) for (uint32_t tx = 0; tx < s->tw; tx++) {
        signed char e = bound[ty * s->tw + tx]; if (e < 0 || (!e && !strict_zero)) continue;
        int ok = 1;
        for (uint32_t y = ty * s->gran.height; ok && y < (ty + 1) * s->gran.height && y < s->h; y++)
            for (uint32_t x = tx * s->gran.width; x < (tx + 1) * s->gran.width && x < s->w; x++) {
                uint32_t v = rb->map[(size_t)y * s->w + x];
                if (v != (e ? pattern(x, y) : 0u)) {
                    if (bad < 4) printf("  %s tile (%u,%u) pixel (%u,%u) = %08x, expected %08x\n", what, tx, ty, x, y, v, e ? pattern(x, y) : 0u);
                    ok = 0; break;
                }
            }
        if (!ok) bad++; else if (e) good_bound++; else good_zero++;
    }
    printf("%s: bound tiles with the pattern %u, unbound tiles reading zero %u%s, wrong %u\n", what, good_bound, good_zero,
           strict_zero ? "" : " (not checked: residencyNonResidentStrict=0)", bad);
    return bad;
}

/* ---------------- P3 ---------------- */
static int phase3(void) {
    D(vkCreateSemaphore)
    struct sparse_img s; int k = make_sparse_img(&s, 1024, 1024, 8, 0); if (k) return k;
    uint32_t ntiles = s.tw * s.th;
    if (ntiles < 8) { printf("SPARSE_PROBE FAIL only %u tiles\n", ntiles); return 2; }
    struct hostbuf pat, rb;
    VkDeviceSize bytes = (VkDeviceSize)s.w * s.h * 4;
    if (make_hostbuf(&pat, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT) || make_hostbuf(&rb, bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT)) {
        printf("SPARSE_PROBE FAIL host buffers\n"); return 2;
    }
    for (uint32_t y = 0; y < s.h; y++) for (uint32_t x = 0; x < s.w; x++) pat.map[(size_t)y * s.w + x] = pattern(x, y);
    memset(rb.map, 0xab, bytes);
    VkSemaphoreCreateInfo sci = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    VkSemaphore sem; if (vkCreateSemaphore(dev, &sci, NULL, &sem)) { printf("SPARSE_PROBE FAIL semaphore\n"); return 2; }
    signed char *bound = calloc(ntiles, 1);
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED; double ms;
    /* three tiles, three non-zero or non-sequential pool offsets: pages 3, 0 and 7 */
    uint32_t tx[3] = { 0, 1, 2 }, ty[3] = { 0, 0, 1 }; int pg[3] = { 3, 0, 7 };
    VkResult r = bind_tiles(&s, 3, tx, ty, pg, sem, &ms);
    printf("bind 3 tiles at pool pages 3,0,7 -> %d in %.2f ms\n", r, ms);
    if (r) { printf("SPARSE_PROBE P3 REFUSED bind %d\n", r); return 4; }
    for (int i = 0; i < 3; i++) bound[ty[i] * s.tw + tx[i]] = 1;
    copy_round(&s, &pat, &rb, 1, sem, &layout, "P3 upload+readback");
    uint32_t bad = check(&s, &rb, bound, "P3 after bind");
    /* unbind tile (1,0): it must read zero again; the others keep their data */
    uint32_t ux = 1, uy = 0; int none = -1;
    r = bind_tiles(&s, 1, &ux, &uy, &none, sem, &ms);
    printf("unbind tile (1,0) -> %d in %.2f ms\n", r, ms);
    if (r) { printf("SPARSE_PROBE P3 REFUSED unbind %d\n", r); return 4; }
    bound[uy * s.tw + ux] = 0;
    memset(rb.map, 0xab, bytes);
    copy_round(&s, &pat, &rb, 0, sem, &layout, "P3 readback after unbind");
    bad += check(&s, &rb, bound, "P3 after unbind");
    /* rebind it to page 5, upload, check */
    int five = 5;
    r = bind_tiles(&s, 1, &ux, &uy, &five, sem, &ms);
    printf("rebind tile (1,0) at pool page 5 -> %d in %.2f ms\n", r, ms);
    if (r) { printf("SPARSE_PROBE P3 REFUSED rebind %d\n", r); return 4; }
    bound[uy * s.tw + ux] = 1;
    memset(rb.map, 0xab, bytes);
    copy_round(&s, &pat, &rb, 1, sem, &layout, "P3 upload+readback after rebind");
    bad += check(&s, &rb, bound, "P3 after rebind");
    printf("SPARSE_PROBE P3 %s\n", bad ? "FAIL" : "PASS");
    fflush(stdout);
    PFN_vkDestroySemaphore ds = (PFN_vkDestroySemaphore)gdpa(dev, "vkDestroySemaphore");
    k = teardown(&s, 3, tx, ty); free_hostbuf(&pat); free_hostbuf(&rb); ds(dev, sem, NULL); free(bound);
    if (k) return k;
    return bad ? 1 : 0;
}

/* ---------------- P4 ---------------- */
static int phase4(void) {
    D(vkCreateSemaphore)
    const uint32_t N = 300;
    struct sparse_img s; int k = make_sparse_img(&s, 4096, 4096, N, 1); if (k) return k;
    uint32_t ntiles = s.tw * s.th;
    if (ntiles < N) { printf("SPARSE_PROBE FAIL only %u tiles for %u binds\n", ntiles, N); return 2; }
    uint32_t *tx = calloc(N, 4), *ty = calloc(N, 4); int *pg = calloc(N, sizeof(int));
    signed char *bound = calloc(ntiles, 1);
    for (uint32_t i = 0; i < N; i++) {   /* every third tile, each its own allocation at offset 0: no two binds can merge */
        uint32_t t = (i * 3) % ntiles; tx[i] = t % s.tw; ty[i] = t / s.tw; pg[i] = (int)(N - 1 - i); bound[t] = 1;
    }
    VkSemaphoreCreateInfo sci = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    VkSemaphore sem; if (vkCreateSemaphore(dev, &sci, NULL, &sem)) { printf("SPARSE_PROBE FAIL semaphore\n"); return 2; }
    double ms; VkResult r = bind_tiles(&s, N, tx, ty, pg, sem, &ms);
    printf("bind %u tiles in one vkQueueBindSparse -> %d in %.2f ms\n", N, r, ms);
    fflush(stdout);
    if (r) { printf("SPARSE_PROBE P4 REFUSED bind of %u tiles: %d (see NVG_MAPPER_* lines)\n", N, r); return 4; }
    struct hostbuf pat, rb; VkDeviceSize bytes = (VkDeviceSize)s.w * s.h * 4;
    if (make_hostbuf(&pat, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT) || make_hostbuf(&rb, bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT)) {
        printf("SPARSE_PROBE FAIL host buffers\n"); return 2;
    }
    for (uint32_t y = 0; y < s.h; y++) for (uint32_t x = 0; x < s.w; x++) pat.map[(size_t)y * s.w + x] = pattern(x, y);
    memset(rb.map, 0xab, bytes);
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
    copy_round(&s, &pat, &rb, 1, sem, &layout, "P4 upload+readback");
    uint32_t bad = check(&s, &rb, bound, "P4");
    printf("SPARSE_PROBE P4 %s\n", bad ? "FAIL" : "PASS");
    PFN_vkDestroySemaphore ds = (PFN_vkDestroySemaphore)gdpa(dev, "vkDestroySemaphore");
    k = teardown(&s, N, tx, ty); free_hostbuf(&pat); free_hostbuf(&rb); ds(dev, sem, NULL); free(bound); free(tx); free(ty); free(pg);
    if (k) return k;
    return bad ? 1 : 0;
}

/* ---------------- P5: nvg-core drives the binds ---------------- */
#define P5_MIPS 10u
static uint32_t pattern5(uint32_t mip, uint32_t x, uint32_t y) { return 0x80000000u | (mip << 24) | (y << 12) | x; }
struct p5 { VkImage img; VkDeviceMemory pool; uint32_t w, h, mips; VkDeviceSize off[P5_MIPS]; struct nvg_sparse_texture *t; };
/* nvg-core binds -> one vkQueueBindSparse (image binds per tile, opaque binds for the mip tail). */
static VkResult p5_submit(struct p5 *q, const struct nvg_sparse_bind *b, size_t n, VkSemaphore sem, double *ms) {
    PFN_vkQueueBindSparse qbs = (PFN_vkQueueBindSparse)gdpa(dev, "vkQueueBindSparse");
    PFN_vkCreateFence cf = (PFN_vkCreateFence)gdpa(dev, "vkCreateFence");
    PFN_vkWaitForFences wf = (PFN_vkWaitForFences)gdpa(dev, "vkWaitForFences");
    PFN_vkDestroyFence df = (PFN_vkDestroyFence)gdpa(dev, "vkDestroyFence");
    VkSparseImageMemoryBind *ib = calloc(n + 1, sizeof *ib);
    VkSparseMemoryBind *ob = calloc(n + 1, sizeof *ob);
    uint32_t ni = 0, no = 0;
    for (size_t i = 0; i < n; i++) {
        VkDeviceMemory m = b[i].page == NVG_NO_PAGE ? VK_NULL_HANDLE : q->pool;
        VkDeviceSize mo = b[i].page == NVG_NO_PAGE ? 0 : (VkDeviceSize)b[i].page * NVG_SPARSE_PAGE;
        if (b[i].tail) ob[no++] = (VkSparseMemoryBind){ b[i].resource_offset, b[i].size, m, mo, 0 };
        else ib[ni++] = (VkSparseImageMemoryBind){ { VK_IMAGE_ASPECT_COLOR_BIT, b[i].mip, b[i].layer },
                                                   { (int32_t)b[i].x, (int32_t)b[i].y, (int32_t)b[i].z }, { b[i].w, b[i].h, b[i].d }, m, mo, 0 };
    }
    VkSparseImageMemoryBindInfo ii = { q->img, ni, ib };
    VkSparseImageOpaqueMemoryBindInfo oi = { q->img, no, ob };
    VkBindSparseInfo bi = { VK_STRUCTURE_TYPE_BIND_SPARSE_INFO, NULL, 0, NULL, 0, NULL, no ? 1u : 0u, &oi, ni ? 1u : 0u, &ii,
                            sem ? 1u : 0u, sem ? &sem : NULL };
    VkFenceCreateInfo fci = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VkFence f; VkResult r = cf(dev, &fci, NULL, &f);
    double t0 = now_ms();
    if (!r) r = qbs(queue, 1, &bi, f);
    if (!r) { r = wf(dev, 1, &f, VK_TRUE, 5000000000ull); if (r) UNCERTAIN("P5 bind fence %d", r); }
    *ms = now_ms() - t0;
    printf("P5 vkQueueBindSparse: %u tile binds + %u mip-tail binds -> %d in %.2f ms\n", ni, no, r, *ms);
    df(dev, f, NULL); free(ib); free(ob);
    if (r) keep_objects = 1;
    return r;
}
/* Waits sem, then [pattern -> every level] and every level -> readback. */
static void p5_copy(struct p5 *q, struct hostbuf *pat, struct hostbuf *rb, int upload, VkSemaphore sem, VkImageLayout *layout, const char *what) {
    PFN_vkCreateCommandPool ccp = (PFN_vkCreateCommandPool)gdpa(dev, "vkCreateCommandPool");
    PFN_vkAllocateCommandBuffers acb = (PFN_vkAllocateCommandBuffers)gdpa(dev, "vkAllocateCommandBuffers");
    PFN_vkBeginCommandBuffer bcb = (PFN_vkBeginCommandBuffer)gdpa(dev, "vkBeginCommandBuffer");
    PFN_vkEndCommandBuffer ecb = (PFN_vkEndCommandBuffer)gdpa(dev, "vkEndCommandBuffer");
    PFN_vkCmdPipelineBarrier pb = (PFN_vkCmdPipelineBarrier)gdpa(dev, "vkCmdPipelineBarrier");
    PFN_vkCmdCopyBufferToImage cbi = (PFN_vkCmdCopyBufferToImage)gdpa(dev, "vkCmdCopyBufferToImage");
    PFN_vkCmdCopyImageToBuffer cib = (PFN_vkCmdCopyImageToBuffer)gdpa(dev, "vkCmdCopyImageToBuffer");
    PFN_vkQueueSubmit qs = (PFN_vkQueueSubmit)gdpa(dev, "vkQueueSubmit");
    PFN_vkCreateFence cf = (PFN_vkCreateFence)gdpa(dev, "vkCreateFence");
    PFN_vkWaitForFences wf = (PFN_vkWaitForFences)gdpa(dev, "vkWaitForFences");
    PFN_vkDestroyFence df = (PFN_vkDestroyFence)gdpa(dev, "vkDestroyFence");
    PFN_vkDestroyCommandPool dcp = (PFN_vkDestroyCommandPool)gdpa(dev, "vkDestroyCommandPool");
    VkCommandPoolCreateInfo cpci = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, 0, fam };
    VkCommandPool pool; if (ccp(dev, &cpci, NULL, &pool)) UNCERTAIN("%s command pool", what);
    VkCommandBufferAllocateInfo cai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, pool, 0, 1 };
    VkCommandBuffer cmd; acb(dev, &cai, &cmd);
    VkCommandBufferBeginInfo cbbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, NULL };
    bcb(cmd, &cbbi);
    VkImageSubresourceRange all = { VK_IMAGE_ASPECT_COLOR_BIT, 0, q->mips, 0, 1 };
    VkBufferImageCopy reg[P5_MIPS];
    for (uint32_t m = 0; m < q->mips; m++) {
        uint32_t w = q->w >> m ? q->w >> m : 1, h = q->h >> m ? q->h >> m : 1;
        reg[m] = (VkBufferImageCopy){ q->off[m], 0, 0, { VK_IMAGE_ASPECT_COLOR_BIT, m, 0, 1 }, { 0, 0, 0 }, { w, h, 1 } };
    }
    if (upload) {
        VkImageMemoryBarrier b = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                                   *layout, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, q->img, all };
        pb(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b);
        cbi(cmd, pat->b, q->img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, q->mips, reg);
        *layout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    }
    VkImageMemoryBarrier b2 = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
                                *layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, q->img, all };
    pb(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b2);
    *layout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    cib(cmd, q->img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rb->b, q->mips, reg);
    VkMemoryBarrier hb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT };
    pb(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &hb, 0, NULL, 0, NULL);
    ecb(cmd);
    VkPipelineStageFlags ws = VK_PIPELINE_STAGE_TRANSFER_BIT;
    VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, 1, &sem, &ws, 1, &cmd, 0, NULL };
    VkFenceCreateInfo fci = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VkFence f; VkResult r = cf(dev, &fci, NULL, &f);
    double t0 = now_ms();
    if (r || (r = qs(queue, 1, &si, f))) UNCERTAIN("%s submit %d", what, r);
    if ((r = wf(dev, 1, &f, VK_TRUE, 5000000000ull))) UNCERTAIN("%s fence %d", what, r);
    printf("%s: semaphore wait + copies of %u levels -> fence %.2f ms\n", what, q->mips, now_ms() - t0);
    df(dev, f, NULL); dcp(dev, pool, NULL);
}
/* Each level against nvg-core's residency: mapped tiles and a mapped tail hold the pattern, the rest reads zero. */
static uint32_t p5_check(struct p5 *q, struct hostbuf *rb, uint32_t gw, uint32_t gh, const char *what) {
    uint32_t bad = 0, good_mapped = 0, good_zero = 0, skipped = 0;
    for (uint32_t m = 0; m < q->mips; m++) {
        uint32_t w = q->w >> m ? q->w >> m : 1, h = q->h >> m ? q->h >> m : 1;
        const uint32_t *px = rb->map + q->off[m] / 4;
        int tail = m >= nvg_sparse_first_mip_in_tail(q->t);
        uint32_t tw = tail ? 1 : (w + gw - 1) / gw, th = tail ? 1 : (h + gh - 1) / gh;
        for (uint32_t ty = 0; ty < th; ty++) for (uint32_t tx = 0; tx < tw; tx++) {
            int mapped = nvg_sparse_is_mapped(q->t, m, 0, tx, ty, 0);
            if (!mapped && !strict_zero) { skipped++; continue; }
            uint32_t x0 = tail ? 0 : tx * gw, y0 = tail ? 0 : ty * gh, x1 = tail ? w : x0 + gw, y1 = tail ? h : y0 + gh;
            int ok = 1;
            for (uint32_t y = y0; ok && y < y1 && y < h; y++) for (uint32_t x = x0; x < x1 && x < w; x++) {
                uint32_t v = px[(size_t)y * w + x], e = mapped ? pattern5(m, x, y) : 0u;
                if (v != e) {
                    if (bad < 6) printf("  %s level %u %s (%u,%u) pixel (%u,%u) = %08x, expected %08x\n", what, m, tail ? "tail" : "tile", tx, ty, x, y, v, e);
                    ok = 0; break;
                }
            }
            if (!ok) bad++; else if (mapped) good_mapped++; else good_zero++;
        }
    }
    printf("%s: mapped regions with the pattern %u, unmapped reading zero %u, not checked %u, wrong %u\n", what, good_mapped, good_zero, skipped, bad);
    return bad;
}
static int phase5(void) {
    D(vkCreateImage) D(vkGetImageMemoryRequirements) D(vkGetImageSparseMemoryRequirements) D(vkAllocateMemory) D(vkCreateSemaphore)
    D(vkDestroyImage) D(vkFreeMemory) D(vkDestroySemaphore)
    struct p5 q; memset(&q, 0, sizeof q); q.w = q.h = 512; q.mips = P5_MIPS;
    /* NVGMetal's verdict on the Metal descriptor first (RGBA8Uint, private, sparse heap with 64 KiB pages). */
    struct nvg_texture_desc td = { NVG_MTL_TEXTURE_2D, 73, NVG_MTL_STORAGE_PRIVATE, NVG_MTL_USAGE_SHADER_READ, q.w, q.h, 1, q.mips, 1, 1, 1, NVG_MTL_SPARSE_PAGE_64 };
    struct nvg_check c = nvg_check_texture(&td);
    printf("P5 nvg_check_texture: %d (%s)\n", c.verdict, c.why);
    if (c.verdict != NVG_OK) { printf("SPARSE_PROBE P5 FAIL rules refuse the descriptor\n"); return 1; }
    VkImageCreateInfo ci = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, NULL, SPARSE, VK_IMAGE_TYPE_2D, VK_FORMAT_R8G8B8A8_UINT, { q.w, q.h, 1 }, q.mips, 1,
                             VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL, BASE_USAGE, VK_SHARING_MODE_EXCLUSIVE, 0, NULL, VK_IMAGE_LAYOUT_UNDEFINED };
    VkResult r = vkCreateImage(dev, &ci, NULL, &q.img);
    if (r) { printf("SPARSE_PROBE P5 REFUSED sparse image: %d\n", r); return 4; }
    VkMemoryRequirements mr; vkGetImageMemoryRequirements(dev, q.img, &mr);
    uint32_t n = 1; VkSparseImageMemoryRequirements sr; vkGetImageSparseMemoryRequirements(dev, q.img, &n, &sr);
    if (n < 1) { printf("SPARSE_PROBE P5 FAIL no sparse requirements\n"); return 2; }
    VkExtent3D g = sr.formatProperties.imageGranularity;
    printf("P5 driver layout: size=%llu alignment=%llu granularity=%ux%ux%u flags=0x%x tailFirstLod=%u tailSize=%llu tailOffset=%llu tailStride=%llu\n",
           (unsigned long long)mr.size, (unsigned long long)mr.alignment, g.width, g.height, g.depth, sr.formatProperties.flags, sr.imageMipTailFirstLod,
           (unsigned long long)sr.imageMipTailSize, (unsigned long long)sr.imageMipTailOffset, (unsigned long long)sr.imageMipTailStride);
    if (mr.alignment != NVG_SPARSE_PAGE) { printf("SPARSE_PROBE P5 FAIL sparse page %llu, nvg-core expects 65536\n", (unsigned long long)mr.alignment); return 1; }
    const uint32_t PAGES = 16;
    struct nvg_sparse_heap *heap = nvg_sparse_heap_create((uint64_t)PAGES * NVG_SPARSE_PAGE);
    struct nvg_sparse_layout l = { q.w, q.h, 1, q.mips, 1, g.width, g.height, g.depth, sr.imageMipTailFirstLod, sr.imageMipTailSize,
                                   sr.imageMipTailOffset, sr.imageMipTailStride, (sr.formatProperties.flags & VK_SPARSE_IMAGE_FORMAT_SINGLE_MIPTAIL_BIT) != 0 };
    const char *why = "?";
    q.t = nvg_sparse_texture_create(heap, &l, &why);
    if (!q.t) { printf("SPARSE_PROBE P5 FAIL nvg-core refuses the driver layout: %s\n", why); return 1; }
    uint32_t tail = nvg_sparse_first_mip_in_tail(q.t);
    struct nvg_size t0 = nvg_sparse_mip_tiles(q.t, 0);
    printf("P5 nvg-core: firstMipmapInTail=%u%s tailSizeInBytes=%llu level 0 = %llux%llu tiles\n", tail, tail < q.mips ? "" : " (no mip tail)", (unsigned long long)nvg_sparse_tail_size(q.t),
           (unsigned long long)t0.width, (unsigned long long)t0.height);
    if (tail < 2 || t0.width < 3 || t0.height < 2) { printf("SPARSE_PROBE P5 FAIL layout too small for the test (tail %u)\n", tail); return 2; }
    uint32_t t = mem_type(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
    if (t == UINT32_MAX) t = mem_type(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, (VkDeviceSize)PAGES * NVG_SPARSE_PAGE, t };
    if (t == UINT32_MAX || (r = vkAllocateMemory(dev, &ai, NULL, &q.pool))) { printf("SPARSE_PROBE P5 FAIL heap of %u pages: %d\n", PAGES, r); return 2; }
    VkDeviceSize bytes = 0;
    for (uint32_t m = 0; m < q.mips; m++) { uint32_t w = q.w >> m ? q.w >> m : 1, h = q.h >> m ? q.h >> m : 1; q.off[m] = bytes; bytes += (VkDeviceSize)w * h * 4; }
    struct hostbuf pat, rb;
    if (make_hostbuf(&pat, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT) || make_hostbuf(&rb, bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT)) { printf("SPARSE_PROBE P5 FAIL host buffers\n"); return 2; }
    for (uint32_t m = 0; m < q.mips; m++) {
        uint32_t w = q.w >> m ? q.w >> m : 1, h = q.h >> m ? q.h >> m : 1;
        for (uint32_t y = 0; y < h; y++) for (uint32_t x = 0; x < w; x++) pat.map[q.off[m] / 4 + (size_t)y * w + x] = pattern5(m, x, y);
    }
    VkSemaphoreCreateInfo sci = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    VkSemaphore sem; if (vkCreateSemaphore(dev, &sci, NULL, &sem)) { printf("SPARSE_PROBE P5 FAIL semaphore\n"); return 2; }

    /* updateTextureMappings with four regions: 3x1 tiles of level 0, tile (1,0) of level 1 (overlapping a second
     * region, so nvg-core must not bind it twice), tile (0,0) of level tail-1, and a region of the last level. */
    struct nvg_region rg[5] = { { { 0, 0, 0 }, { 3, 1, 1 } }, { { 1, 0, 0 }, { 1, 1, 1 } }, { { 0, 0, 0 }, { 2, 1, 1 } },
                                { { 0, 0, 0 }, { 1, 1, 1 } }, { { 0, 0, 0 }, { 1, 1, 1 } } };
    uint32_t mips[5] = { 0, 1, 1, tail - 1, q.mips - 1 }, slices[5] = { 0 };
    struct nvg_sparse_bind b[64]; size_t nb = 0; double ms;
    c = nvg_sparse_update(q.t, NVG_MTL_SPARSE_MAP, rg, mips, slices, 5, b, 64, &nb);
    printf("P5 nvg_sparse_update map: %d (%s) %zu binds, heap %u of %u pages free\n", c.verdict, c.why, nb, nvg_sparse_heap_free_pages(heap), PAGES);
    if (c.verdict != NVG_OK) { printf("SPARSE_PROBE P5 FAIL nvg-core map\n"); return 1; }
    for (size_t i = 0; i < nb; i++)
        printf("  bind %zu: %s level %u (%u,%u) %ux%u resourceOffset=%llu size=%llu page %u\n", i, b[i].tail ? "tail" : "tile", b[i].mip, b[i].x, b[i].y,
               b[i].w, b[i].h, (unsigned long long)b[i].resource_offset, (unsigned long long)b[i].size, b[i].page);
    if ((r = p5_submit(&q, b, nb, sem, &ms))) { printf("SPARSE_PROBE P5 REFUSED map %d (see NVG_MAPPER_* lines)\n", r); return 4; }
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
    memset(rb.map, 0xab, bytes);
    p5_copy(&q, &pat, &rb, 1, sem, &layout, "P5 upload+readback");
    uint32_t bad = p5_check(&q, &rb, g.width, g.height, "P5 after map");

    /* Unmap tile (1,0) of level 0 and the whole tail, named through its first level (or, on a driver without a mip
     * tail, the single tile of the last level). */
    struct nvg_region ur[2] = { { { 1, 0, 0 }, { 1, 1, 1 } }, { { 0, 0, 0 }, { 1, 1, 1 } } };
    uint32_t umips[2] = { 0, tail < q.mips ? tail : q.mips - 1 };
    c = nvg_sparse_update(q.t, NVG_MTL_SPARSE_UNMAP, ur, umips, slices, 2, b, 64, &nb);
    printf("P5 nvg_sparse_update unmap: %d (%s) %zu binds, heap %u free\n", c.verdict, c.why, nb, nvg_sparse_heap_free_pages(heap));
    if (c.verdict != NVG_OK || nb != 2) { printf("SPARSE_PROBE P5 FAIL nvg-core unmap\n"); return 1; }
    if ((r = p5_submit(&q, b, nb, sem, &ms))) { printf("SPARSE_PROBE P5 REFUSED unmap %d\n", r); return 4; }
    memset(rb.map, 0xab, bytes);
    p5_copy(&q, &pat, &rb, 0, sem, &layout, "P5 readback after unmap");
    bad += p5_check(&q, &rb, g.width, g.height, "P5 after unmap");

    /* Release: nvg-core unbinds what is left, the heap is whole again, then the image and the pool go. */
    nb = nvg_sparse_texture_release(q.t, b, 64);
    printf("P5 release: %zu unbinds, heap %u of %u free\n", nb, nvg_sparse_heap_free_pages(heap), PAGES);
    if (nvg_sparse_heap_free_pages(heap) != PAGES) bad++;
    if (nb && (r = p5_submit(&q, b, nb, VK_NULL_HANDLE, &ms))) { printf("SPARSE_PROBE P5 REFUSED release %d\n", r); return 4; }
    printf("SPARSE_PROBE P5 %s\n", bad ? "FAIL" : "PASS");
    fflush(stdout);
    PFN_vkDeviceWaitIdle wi = (PFN_vkDeviceWaitIdle)gdpa(dev, "vkDeviceWaitIdle");
    if (wi && wi(dev)) UNCERTAIN("P5 vkDeviceWaitIdle");
    vkDestroyImage(dev, q.img, NULL); vkFreeMemory(dev, q.pool, NULL);
    free_hostbuf(&pat); free_hostbuf(&rb); vkDestroySemaphore(dev, sem, NULL);
    nvg_sparse_texture_destroy(q.t); nvg_sparse_heap_destroy(heap);
    return bad ? 1 : 0;
}

int main(int argc, char **argv) {
    const char *lib = argc > 1 ? argv[1] : "build/libnvg_vulkan.dylib";
    if (getenv("NVG_PROBE_PHASES")) phases = getenv("NVG_PROBE_PHASES");
    void *h = dlopen(lib, RTLD_NOW | RTLD_LOCAL);
    if (!h) { printf("SPARSE_PROBE FAIL dlopen %s\n", dlerror()); return 2; }
    VkResult (*neg)(uint32_t *) = (VkResult (*)(uint32_t *))dlsym(h, "vk_icdNegotiateLoaderICDInterfaceVersion");
    gipa = (PFN_icd_gipa)dlsym(h, "vk_icdGetInstanceProcAddr");
    const char *(*identity)(void) = (const char *(*)(void))dlsym(h, "nvg_backend_identity_v1");
    int (*rmstats)(uint64_t *) = (int (*)(uint64_t *))dlsym(h, "nvg_backend_rm_stats_v1");
    /* NVG_SPARSE_PROBE_HOST=1: run against any Vulkan ICD (lavapipe in the cloud) to test the probe itself.
     * Such a run is never evidence about the RTX 5050. */
    int host = getenv("NVG_SPARSE_PROBE_HOST") && !strcmp(getenv("NVG_SPARSE_PROBE_HOST"), "1");
    if (!neg || !gipa || (!identity && !host)) { printf("SPARSE_PROBE FAIL facade exports\n"); return 2; }
    uint32_t v = 5; VkResult r = neg(&v);
    if (r) { const char *(*err)(void) = (const char *(*)(void))dlsym(h, "nvg_backend_error_v1"); printf("SPARSE_PROBE FAIL load: %s\n", err ? err() : "?"); return 2; }
    printf("identity=%s phases=%s%s\n", identity ? identity() : "?", phases, host ? " HOST_TEST_NOT_EVIDENCE" : "");
    PFN_vkCreateInstance ci = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
    VkApplicationInfo ai = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, "xnu-nvg-sparse-probe", 1, "xnu-nvg", 1, VK_API_VERSION_1_3 };
    VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &ai, 0, NULL, 0, NULL };
    if (!ci || (r = ci(&ici, NULL, &inst))) { printf("SPARSE_PROBE FAIL vkCreateInstance %d\n", r); return 2; }
    I(vkEnumeratePhysicalDevices) I(vkGetPhysicalDeviceProperties2) I(vkGetPhysicalDeviceMemoryProperties) I(vkDestroyInstance)
    uint32_t n = 1; if (vkEnumeratePhysicalDevices(inst, &n, &pd) || n != 1) { printf("SPARSE_PROBE FAIL physical device\n"); return 2; }
    VkPhysicalDeviceDriverProperties drv = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES };
    VkPhysicalDeviceProperties2 p2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &drv };
    vkGetPhysicalDeviceProperties2(pd, &p2);
    printf("device=%s id=%04x:%04x driver=%s %s\n", p2.properties.deviceName, p2.properties.vendorID, p2.properties.deviceID, drv.driverName, drv.driverInfo);
    if (!host && (p2.properties.vendorID != 0x10de || drv.driverID != VK_DRIVER_ID_NVIDIA_PROPRIETARY)) { printf("SPARSE_PROBE FAIL not the proprietary NVIDIA driver\n"); return 2; }
    vkGetPhysicalDeviceMemoryProperties(pd, &mp);
    strict_zero = p2.properties.sparseProperties.residencyNonResidentStrict != 0;
    int rc = 0;
    if (want('1')) { int k = phase1(); if (k > rc) rc = k; }
    if (want('2') || want('3') || want('4') || want('5')) {
        int k = make_device(); if (k) { printf("SPARSE_PROBE DONE rc=%d\n", k > rc ? k : rc); return k > rc ? k : rc; }
        if (want('2')) { k = phase2(); if (k > rc) rc = k; }
        if (want('3')) { k = phase3(); if (k > rc) rc = k; }
        if (want('4') && !keep_objects) { k = phase4(); if (k > rc) rc = k; }
        else if (want('4')) printf("SPARSE_PROBE P4 SKIPPED after a refused bind: run it alone (NVG_PROBE_PHASES=4)\n");
        if (want('5') && !keep_objects) { k = phase5(); if (k > rc) rc = k; }
        else if (want('5')) printf("SPARSE_PROBE P5 SKIPPED after a refused bind: run it alone (NVG_PROBE_PHASES=5)\n");
        /* a phase that went uncertain already left through _exit(3); after a refused bind nothing is torn down */
        if (keep_objects) { printf("SPARSE_PROBE DONE rc=%d (bindings unknown after a refusal: no teardown)\n", rc); fflush(stdout); _exit(rc); }
        PFN_vkDeviceWaitIdle wi = (PFN_vkDeviceWaitIdle)gdpa(dev, "vkDeviceWaitIdle");
        PFN_vkDestroyDevice dd = (PFN_vkDestroyDevice)gdpa(dev, "vkDestroyDevice");
        if (wi && wi(dev)) UNCERTAIN("vkDeviceWaitIdle");
        if (dd) dd(dev, NULL);
    }
    vkDestroyInstance(inst, NULL);
    uint64_t st[7] = { 0 };
    if (rmstats && !rmstats(st)) printf("rm_descriptors opened=%llu closed=%llu open_failed=%llu close_failed=%llu\n",
                                        (unsigned long long)st[0], (unsigned long long)st[1], (unsigned long long)st[3], (unsigned long long)st[4]);
    printf("SPARSE_PROBE DONE rc=%d\n", rc);
    return rc;
}
