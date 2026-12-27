/* NVGVideo's VideoToolbox decoder (BNDL loaded by VTDecoderXPCService). GPL-3.0-only.
 *
 * The decoder ABI below is declared from the census of 24H241 (../macos-24H241/README.md and the second census in
 * VT-INTEGRACION.md): factory (codecType, allocator, VTVideoDecoderRef *out) -> VTVideoDecoderGetClassID ->
 * CMDerivedObjectCreate(allocator, &vtable, classID, &obj); a 24-byte vtable {0, CMBaseClass *, VTVideoDecoderClass *},
 * both classes packed at 4 bytes; VTVideoDecoderClass version 3 with 11 pointer slots. Nothing here is Apple's code.
 * The engine is nvg_vt.c (host-tested); this file only adapts CoreMedia/CoreVideo objects to it. */
#include <CoreFoundation/CoreFoundation.h>
#include <CoreMedia/CoreMedia.h>
#include <CoreVideo/CoreVideo.h>
#include <IOSurface/IOSurfaceRef.h>
#include <VideoToolbox/VideoToolbox.h>
#include <dispatch/dispatch.h>
#include <dlfcn.h>
#include <os/log.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../nvg_vt.h"
#include "../../../include/nvg_api.h"
#include "../../../include/nvg_binding_abi.h"

/* ---- the measured ABI ---- */
typedef struct NVGOpaqueObject *NVGObjectRef;          /* CMBaseObjectRef == VTVideoDecoderRef */
typedef struct NVGOpaqueSession *NVGSessionRef;        /* VTVideoDecoderSession */
typedef struct NVGOpaqueFrame *NVGFrameRef;            /* VTVideoDecoderFrame */

#pragma pack(push, 4)
typedef struct {
    uint32_t version;                                   /* 1 */
    size_t derived_storage_size;
    Boolean (*equal)(NVGObjectRef, NVGObjectRef);
    OSStatus (*invalidate)(NVGObjectRef);
    void (*finalize)(NVGObjectRef);
    CFStringRef (*copy_debug_description)(NVGObjectRef);
    OSStatus (*copy_property)(NVGObjectRef, CFStringRef, CFAllocatorRef, void *);
    OSStatus (*set_property)(NVGObjectRef, CFStringRef, CFTypeRef);
    OSStatus (*notification_barrier)(NVGObjectRef);
    const void *protocol_table;
} NVGBaseClass;
typedef struct {
    uint32_t version;                                   /* 3 */
    OSStatus (*start_session)(NVGObjectRef, NVGSessionRef, CMVideoFormatDescriptionRef);
    OSStatus (*decode_frame)(NVGObjectRef, NVGFrameRef, CMSampleBufferRef, VTDecodeFrameFlags, VTDecodeInfoFlags *);
    OSStatus (*copy_supported_property_dictionary)(NVGObjectRef, CFDictionaryRef *);
    OSStatus (*set_properties)(NVGObjectRef, CFDictionaryRef);
    OSStatus (*copy_serializable_properties)(NVGObjectRef, CFAllocatorRef, CFDictionaryRef *);
    Boolean (*can_accept_format_description)(NVGObjectRef, CMFormatDescriptionRef);
    OSStatus (*finish_delayed_frames)(NVGObjectRef);
    void *start_tile_session, *decode_tile, *finish_delayed_tiles, *reserved;   /* tiles: NULL, as H264SW leaves +34 */
} NVGDecoderClass;
typedef struct { void *reserved; const NVGBaseClass *base; const NVGDecoderClass *decoder; } NVGVTable;
#pragma pack(pop)

extern const void *VTVideoDecoderGetClassID(void);
extern NVGObjectRef VTVideoDecoderGetCMBaseObject(NVGObjectRef);
extern OSStatus CMDerivedObjectCreate(CFAllocatorRef, const void *vtable, const void *class_id, NVGObjectRef *out);
extern void *CMBaseObjectGetDerivedStorage(NVGObjectRef);
extern OSStatus VTDecoderSessionEmitDecodedFrame(NVGSessionRef, NVGFrameRef, OSStatus, VTDecodeInfoFlags, CVImageBufferRef);
extern CVPixelBufferPoolRef VTDecoderSessionGetPixelBufferPool(NVGSessionRef);
extern OSStatus VTDecoderSessionSetPixelBufferAttributes(NVGSessionRef, CFDictionaryRef);
extern CFDictionaryRef VTDecoderSessionGetDestinationPixelBufferAttributes(NVGSessionRef);

#define NVG_ERR_VALUE_NOT_AVAILABLE (-12900)            /* kVTPropertyNotSupportedErr: what AppleH264SW answers for an unknown key */
#define NVG_RUNTIME_DEFAULT "/Library/GPUBundles/NVGMetal.bundle/Contents/MacOS/NVGMetal"   /* exports nvg_runtime_* (12-dic) */

static os_log_t lg(void) { static os_log_t l; static dispatch_once_t o; dispatch_once(&o, ^{ l = os_log_create("org.xnu-nvg.nvgvideo", "decoder"); }); return l; }

/* ---- one runtime and one nvg_video per process ---- */
static pthread_once_t g_once = PTHREAD_ONCE_INIT;
static nvg_video *g_video;
static char g_why[512];

static void open_video(void);
/* The process's nvg_video (NULL when the GPU is not reachable; why says why), shared with NVGVideoEncoder.c */
nvg_video *NVGVideoPlugin_Video(const char **why)
{
    pthread_once(&g_once, open_video);
    if (why) *why = g_why;
    return g_video;
}

static void open_video(void)
{
    /* the NVGMetal this library is packed with (Contents/MacOS), else the installed one */
    const char *path = getenv("NVGVIDEO_RUNTIME");
    Dl_info me; char own[1024]; const char *cut;
    if (!path && dladdr((const void *)open_video, &me) && me.dli_fname && (cut = strrchr(me.dli_fname, '/')) &&
        (size_t)snprintf(own, sizeof own, "%.*s/NVGMetal", (int)(cut - me.dli_fname), me.dli_fname) < sizeof own && !access(own, R_OK)) path = own;
    if (!path) path = NVG_RUNTIME_DEFAULT;
    void *h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!h) { snprintf(g_why, sizeof g_why, "dlopen %s: %s", path, dlerror()); return; }
    nvg_result (*open_fn)(const nvg_runtime_open_info *, nvg_runtime **) = dlsym(h, "nvg_runtime_open");
    nvg_result (*vk_fn)(nvg_runtime *, nvg_vk_entry *) = dlsym(h, "nvg_runtime_vk");
    const char *(*err_fn)(const nvg_runtime *) = dlsym(h, "nvg_runtime_error");
    if (!open_fn || !vk_fn || !err_fn) { snprintf(g_why, sizeof g_why, "%s lacks the NGI entry points", path); return; }
    nvg_runtime *rt = NULL;
    nvg_runtime_open_info oi = { { NVG_STRUCT_RUNTIME_OPEN_INFO, sizeof oi }, NVG_API_VERSION, NVG_BINDING_ABI_VERSION, 0, 0, "nvgvideo" };
    nvg_result r = open_fn(&oi, &rt);
    if (r != NVG_OK) { const char *e = err_fn(rt); snprintf(g_why, sizeof g_why, "nvg_runtime_open %d: %s", (int)r, e ? e : "?"); return; }
    nvg_vk_entry ve = { { NVG_STRUCT_VK_ENTRY, sizeof ve }, 0, 0, NULL };
    if ((r = vk_fn(rt, &ve)) != NVG_OK || !ve.get_instance_proc_addr) { snprintf(g_why, sizeof g_why, "nvg_runtime_vk %d: %s", (int)r, err_fn(rt)); return; }
    if (nvg_video_open((PFN_vkGetInstanceProcAddr)(void *)ve.get_instance_proc_addr, "nvgvideo", &g_video, g_why, sizeof g_why))
        g_video = NULL;
}

/* ---- the decoder ---- */
typedef struct {
    NVGSessionRef session;
    nvg_vt *vt;
    CMVideoCodecType codec;
    CFDataRef extradata;
    uint32_t pf, w, h;                                  /* the pool's current attributes */
    CVPixelBufferPoolRef own_pool;                      /* made from the client's destination attributes, when they fit */
    CFDictionaryRef colour;                             /* the format description's colour, attached to every picture */
    int full;                                           /* full-range samples (the format description says so): 420f/xf20 */
    int bgra;                                           /* the client takes only BGRA: our own BGRA pool, converted at deliver */
    int bt601;                                          /* the stream's matrix is BT.601 (else BT.709) */
    VTPixelTransferSessionRef xfer;                     /* BGRA path: Apple's own 4:2:0 -> BGRA transfer, made at first use */
    CVPixelBufferPoolRef xfer_pool;                     /* its IOSurface 4:2:0 sources (sized as the last picture) */
    uint32_t xfer_w, xfer_h, xfer_pf;
    CVPixelBufferRef held[16]; unsigned held_next, hold; /* V6: the last pictures emitted, still referenced here */
    pthread_mutex_t held_lock;
} NVGDecoder;

/* V6: Firefox decodes in one process (plugin-container) and draws in another, which takes the picture's IOSurface by number a
 * few milliseconds later; a buffer released at once can go back to the pool and be written with the next picture in between
 * (the reference driver saw old or half-written pictures there). So in plugin-container each picture is let go only after 8
 * later ones; elsewhere at once (8 pictures are ~25 MB at 1080p, 100-200 MB at 4K). NVGVIDEO_HOLD=N sets it in any process
 * (0 = none, at most 16). */
static unsigned hold_for_process(void)
{
    const char *e = getenv("NVGVIDEO_HOLD");
    if (e && *e) { long n = strtol(e, NULL, 10); return n < 0 ? 0 : n > 16 ? 16 : (unsigned)n; }
    return !strcmp(getprogname(), "plugin-container") ? 8 : 0;
}
static void hold_picture(NVGDecoder *s, CVPixelBufferRef pb)
{
    if (!s->hold || !pb) return;
    CVPixelBufferRef old;
    pthread_mutex_lock(&s->held_lock);
    old = s->held[s->held_next]; s->held[s->held_next] = CVPixelBufferRetain(pb); s->held_next = (s->held_next + 1) % s->hold;
    pthread_mutex_unlock(&s->held_lock);
    if (old) CVPixelBufferRelease(old);
}
static void hold_release_all(NVGDecoder *s)
{
    pthread_mutex_lock(&s->held_lock);
    for (unsigned i = 0; i < 16; i++) if (s->held[i]) { CVPixelBufferRelease(s->held[i]); s->held[i] = NULL; }
    s->held_next = 0;
    pthread_mutex_unlock(&s->held_lock);
}

static NVGDecoder *st(NVGObjectRef d) { return CMBaseObjectGetDerivedStorage(VTVideoDecoderGetCMBaseObject(d)); }
static NVGDecoder *st_base(NVGObjectRef o) { return CMBaseObjectGetDerivedStorage(o); }

static CFNumberRef num(int32_t v) { return CFNumberCreate(NULL, kCFNumberSInt32Type, &v); }

/* Does the client's destination take pf: it names pf (a number or an array of them), or no format at all (AVPlayerLayer, so
 * QuickTime: only IOSurfaceCoreAnimationCompatibility, K1 14-dic; without it in our buffers VideoToolbox copies every frame)? */
static int dst_takes(CFDictionaryRef dst, uint32_t pf)
{
    if (!dst) return 0;
    CFTypeRef f = CFDictionaryGetValue(dst, kCVPixelBufferPixelFormatTypeKey);
    if (!f) return 1;
    if (CFGetTypeID(f) == CFNumberGetTypeID()) { int32_t v = 0; return CFNumberGetValue(f, kCFNumberSInt32Type, &v) && (uint32_t)v == pf; }
    if (CFGetTypeID(f) != CFArrayGetTypeID()) return 0;
    for (CFIndex i = 0; i < CFArrayGetCount(f); i++) {
        CFTypeRef e = CFArrayGetValueAtIndex(f, i); int32_t v = 0;
        if (e && CFGetTypeID(e) == CFNumberGetTypeID() && CFNumberGetValue(e, kCFNumberSInt32Type, &v) && (uint32_t)v == pf) return 1;
    }
    return 0;
}
static int dst_size_is(CFDictionaryRef dst, CFStringRef key, uint32_t want)
{
    CFTypeRef n = CFDictionaryGetValue(dst, key); int32_t v = 0;
    return !n || (CFGetTypeID(n) == CFNumberGetTypeID() && CFNumberGetValue(n, kCFNumberSInt32Type, &v) && (uint32_t)v == want);
}

/* The pictures are written by the CPU into IOSurface-backed buffers. Whatever the client does not take as they are, VideoToolbox
 * and MediaToolbox convert or copy again on the GPU, a copy per frame of a surface the CPU has just written (QuickTime, 14-dic:
 * gray pictures until the pool's surfaces have been seen once). So the buffers follow the client's destination attributes when
 * the format is ours, are always Metal-compatible, and come from a pool of our own when the client's format and size fit. */
static int set_pool(NVGDecoder *s, uint32_t pf, uint32_t w, uint32_t h)
{
    CFDictionaryRef dst = VTDecoderSessionGetDestinationPixelBufferAttributes(s->session);
    if (dst && CFGetTypeID(dst) != CFDictionaryGetTypeID()) dst = NULL;
    if (dst) {                                          /* what the client asked for, once per pool (matching it avoids a transfer) */
        CFStringRef ds = CFCopyDescription(dst); char t[1536] = "?";
        if (ds) { CFStringGetCString(ds, t, sizeof t, kCFStringEncodingUTF8); CFRelease(ds); }
        for (char *c = t; *c; c++) if (*c == '\n') *c = ' ';
        os_log(lg(), "destination attributes: %{public}s", t);
    }
    const int takes = dst_takes(dst, pf);
    /* A client that names only BGRA (Unity's Apple Arcade intro, K1 15-dic: BGRA + MetalCompatibility) got our 4:2:0 converted
     * by VideoToolbox into its own pool, and WindowServer showed a whole black frame now and then. The reference driver writes
     * the client's own format into a pool of its own: so do we, converting on the CPU at deliver (8-bit 4:2:0 only).
     * Opt-in (NVGVIDEO_BGRA=1) until it delivers more than one picture per session in the game. */
    const char *bo = getenv("NVGVIDEO_BGRA");
    const uint32_t bgra_pf = kCVPixelFormatType_32BGRA;
    const int bgra = !takes && dst && CFDictionaryGetValue(dst, kCVPixelBufferPixelFormatTypeKey) && dst_takes(dst, bgra_pf) &&
                     (pf == kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange || pf == kCVPixelFormatType_420YpCbCr8BiPlanarFullRange) &&
                     bo && bo[0] == '1';   /* opt-in: K1 15-dic, by default the game got one picture per session (the apple stayed) */
    if (bgra) {
        CFMutableDictionaryRef ab = CFDictionaryCreateMutableCopy(NULL, 0, dst);
        if (!ab) return -1;
        CFNumberRef bpf = num((int32_t)bgra_pf), bw = num((int32_t)w), bh = num((int32_t)h);
        CFDictionarySetValue(ab, kCVPixelBufferPixelFormatTypeKey, bpf);
        CFDictionarySetValue(ab, kCVPixelBufferWidthKey, bw);
        CFDictionarySetValue(ab, kCVPixelBufferHeightKey, bh);
        if (!CFDictionaryContainsKey(ab, kCVPixelBufferIOSurfacePropertiesKey)) {
            CFDictionaryRef ios = CFDictionaryCreate(NULL, NULL, NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
            if (ios) { CFDictionarySetValue(ab, kCVPixelBufferIOSurfacePropertiesKey, ios); CFRelease(ios); }
        }
        CFDictionarySetValue(ab, kCVPixelBufferMetalCompatibilityKey, kCFBooleanTrue);
        CFRelease(bpf); CFRelease(bw); CFRelease(bh);
        if (s->own_pool) { CVPixelBufferPoolRelease(s->own_pool); s->own_pool = NULL; }
        OSStatus eb = VTDecoderSessionSetPixelBufferAttributes(s->session, ab);
        if (!eb && CVPixelBufferPoolCreate(NULL, NULL, ab, &s->own_pool) != kCVReturnSuccess) s->own_pool = NULL;
        CFRelease(ab);
        if (!eb && s->own_pool) {
            CFTypeRef m = s->colour ? CFDictionaryGetValue(s->colour, kCVImageBufferYCbCrMatrixKey) : NULL;
            s->bt601 = m && CFGetTypeID(m) == CFStringGetTypeID() &&
                       (CFEqual(m, kCVImageBufferYCbCrMatrix_ITU_R_601_4) || CFEqual(m, kCVImageBufferYCbCrMatrix_SMPTE_240M_1995));
            os_log(lg(), "pool %ux%u 'BGRA' (client format BGRA only): own pool yes, 4:2:0 converted by the CPU (%s, %s range)", w, h,
                   s->bt601 ? "BT.601" : "BT.709", pf == kCVPixelFormatType_420YpCbCr8BiPlanarFullRange ? "full" : "video");
            s->bgra = 1; s->pf = pf; s->w = w; s->h = h;
            return 0;
        }
        os_log(lg(), "pool %ux%u 'BGRA': no own pool (%d): VideoToolbox converts", w, h, (int)eb);
    }
    s->bgra = 0;
    CFMutableDictionaryRef a = takes ? CFDictionaryCreateMutableCopy(NULL, 0, dst)
                                     : CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    if (!a) return -1;
    CFNumberRef npf = num((int32_t)pf), nw = num((int32_t)w), nh = num((int32_t)h);
    CFDictionarySetValue(a, kCVPixelBufferPixelFormatTypeKey, npf);
    CFDictionarySetValue(a, kCVPixelBufferWidthKey, nw);
    CFDictionarySetValue(a, kCVPixelBufferHeightKey, nh);
    if (!CFDictionaryContainsKey(a, kCVPixelBufferIOSurfacePropertiesKey)) {
        CFDictionaryRef ios = CFDictionaryCreate(NULL, NULL, NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        if (ios) { CFDictionarySetValue(a, kCVPixelBufferIOSurfacePropertiesKey, ios); CFRelease(ios); }
    }
    CFDictionarySetValue(a, kCVPixelBufferMetalCompatibilityKey, kCFBooleanTrue);
    CFRelease(npf); CFRelease(nw); CFRelease(nh);
    OSStatus e = VTDecoderSessionSetPixelBufferAttributes(s->session, a);
    if (s->own_pool) { CVPixelBufferPoolRelease(s->own_pool); s->own_pool = NULL; }
    const char *off = getenv("NVGVIDEO_OWN_POOL");
    if (!e && takes && dst_size_is(dst, kCVPixelBufferWidthKey, w) && dst_size_is(dst, kCVPixelBufferHeightKey, h) && !(off && off[0] == '0') &&
        CVPixelBufferPoolCreate(NULL, NULL, a, &s->own_pool) != kCVReturnSuccess)
        s->own_pool = NULL;
    os_log(lg(), "pool %ux%u '%c%c%c%c': client format %s, own pool %s", w, h, (char)(pf >> 24), (char)(pf >> 16), (char)(pf >> 8), (char)pf,
           !dst ? "none" : takes ? "ours" : "other", s->own_pool ? "yes" : "no");
    CFRelease(a);
    if (e) return -1;
    s->pf = pf; s->w = w; s->h = h;
    return 0;
}

/* The colour of the stream (primaries, transfer, matrix, HDR metadata), as the format description gives it */
static CFDictionaryRef copy_colour(CMFormatDescriptionRef fd)
{
    const CFStringRef key[] = { kCMFormatDescriptionExtension_ColorPrimaries, kCMFormatDescriptionExtension_TransferFunction,
                                kCMFormatDescriptionExtension_YCbCrMatrix, kCMFormatDescriptionExtension_MasteringDisplayColorVolume,
                                kCMFormatDescriptionExtension_ContentLightLevelInfo };
    const CFStringRef att[] = { kCVImageBufferColorPrimariesKey, kCVImageBufferTransferFunctionKey, kCVImageBufferYCbCrMatrixKey,
                                kCVImageBufferMasteringDisplayColorVolumeKey, kCVImageBufferContentLightLevelInfoKey };
    CFMutableDictionaryRef c = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    for (size_t i = 0; c && i < sizeof key / sizeof key[0]; i++) {
        CFTypeRef v = CMFormatDescriptionGetExtension(fd, key[i]);
        if (v) CFDictionarySetValue(c, att[i], v);
    }
    if (c && !CFDictionaryGetCount(c)) { CFRelease(c); c = NULL; }
    return c;
}

static int acquire(void *ctx, uint32_t pf, uint32_t w, uint32_t h, nvg_vt_buf *b)
{
    NVGDecoder *s = ctx;
    /* the same bytes; only the range the client reads them with differs */
    if (s->full) pf = pf == kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange ? kCVPixelFormatType_420YpCbCr8BiPlanarFullRange
                    : pf == kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange ? kCVPixelFormatType_420YpCbCr10BiPlanarFullRange : pf;
    if ((pf != s->pf || w != s->w || h != s->h) && set_pool(s, pf, w, h)) return -1;
    CVPixelBufferPoolRef pool = s->own_pool ? s->own_pool : VTDecoderSessionGetPixelBufferPool(s->session);
    CVPixelBufferRef pb = NULL;
    if (!pool || CVPixelBufferPoolCreatePixelBuffer(NULL, pool, &pb) || !pb) return -1;
    if (s->bgra) {   /* the decoder writes 4:2:0 into a block of ours; deliver converts it into pb and frees it */
        const size_t yw = ((size_t)w + 63) & ~(size_t)63, ch = ((size_t)h + 1) / 2;
        uint8_t *blk = malloc(yw * h + yw * ch);
        if (!blk) { CFRelease(pb); return -1; }
        b->plane[0] = blk; b->stride[0] = yw; b->plane[1] = blk + yw * h; b->stride[1] = yw;
        b->handle = pb;
        return 0;
    }
    if (CVPixelBufferLockBaseAddress(pb, 0)) { CFRelease(pb); return -1; }
    for (int p = 0; p < 2; p++) { b->plane[p] = CVPixelBufferGetBaseAddressOfPlane(pb, (size_t)p); b->stride[p] = CVPixelBufferGetBytesPerRowOfPlane(pb, (size_t)p); }
    b->handle = pb;
    /* PA7: the picture's IOSurface names its pages; the GPU writes the frame straight into them (host_keep holds it) */
    IOSurfaceRef ios = CVPixelBufferGetIOSurface(pb);
    b->key = (uint64_t)(uintptr_t)ios;
    return 0;
}

/* PA7: an IOSurface whose pages stay imported for the next pictures of the pool is retained for as long as they are, so its
 * pages cannot go back to the system under the import */
static void host_keep(void *ctx, uint64_t key) { (void)ctx; if (key) CFRetain((CFTypeRef)(uintptr_t)key); }
static void host_drop(void *ctx, uint64_t key) { (void)ctx; if (key) CFRelease((CFTypeRef)(uintptr_t)key); }

/* 8-bit 4:2:0 bi-planar to BGRA (alpha 255), 16.16 fixed point. Chroma upsampled as VideoToolbox does for its own transfer
 * (K1 15-dic: nearest chroma left up to 100 of difference at colour edges): vertically 3/4 of the nearer chroma row and 1/4 of
 * the other (chroma sited between two luma rows), horizontally co-sited with the even pixels and averaged for the odd ones. */
static void nv12_to_bgra(const nvg_vt_buf *b, uint8_t *dst, size_t dstride, uint32_t w, uint32_t h, int full, int bt601)
{
    const int32_t ky = full ? 65536 : 76309;                                   /* 1, 255/219 */
    const int32_t kc = full ? 65536 : 74711;                                   /* 1, 255/224 */
    const int32_t rv = bt601 ? 91881 : 103206, gu = bt601 ? 22554 : 12276, gv = bt601 ? 46802 : 30679, bu = bt601 ? 116130 : 121609;
    const int32_t y0 = full ? 0 : 16;
    const uint32_t cw = (w + 1) / 2, ch = (h + 1) / 2;
    uint16_t *row = malloc((size_t)cw * 2 * sizeof *row);                      /* this row's chroma pairs, vertically filtered, x4 */
    if (!row) return;
    for (uint32_t y = 0; y < h; y++) {
        const uint32_t cy = y / 2, ny = (y & 1) ? (cy + 1 < ch ? cy + 1 : cy) : (cy ? cy - 1 : 0);
        const uint8_t *c0 = b->plane[1] + (size_t)cy * b->stride[1], *c1 = b->plane[1] + (size_t)ny * b->stride[1];
        for (uint32_t i = 0; i < 2 * cw; i++) row[i] = (uint16_t)(3 * c0[i] + c1[i]);
        const uint8_t *yl = b->plane[0] + (size_t)y * b->stride[0];
        uint8_t *o = dst + (size_t)y * dstride;
        for (uint32_t x = 0; x < w; x++) {
            const uint32_t k = x / 2, k1 = (x & 1) && k + 1 < cw ? k + 1 : k;
            /* x8 when averaged, x4 otherwise: bring both to x8, round, back to 8 bits less 128 */
            const int32_t u8 = (x & 1) ? row[2 * k] + row[2 * k1] : 2 * row[2 * k];
            const int32_t v8 = (x & 1) ? row[2 * k + 1] + row[2 * k1 + 1] : 2 * row[2 * k + 1];
            const int32_t Y = ((int32_t)yl[x] - y0) * ky;
            const int64_t U = (int64_t)(u8 - 1024) * kc, V = (int64_t)(v8 - 1024) * kc;   /* chroma - 128, x8 x65536 */
            const int64_t Y16 = (int64_t)Y << 3;
            int32_t r = (int32_t)((Y16 + ((rv * V) >> 16) + (1 << 18)) >> 19);
            int32_t g = (int32_t)((Y16 - ((gu * U) >> 16) - ((gv * V) >> 16) + (1 << 18)) >> 19);
            int32_t bl = (int32_t)((Y16 + ((bu * U) >> 16) + (1 << 18)) >> 19);
            o[4 * x + 0] = (uint8_t)(bl < 0 ? 0 : bl > 255 ? 255 : bl);
            o[4 * x + 1] = (uint8_t)(g < 0 ? 0 : g > 255 ? 255 : g);
            o[4 * x + 2] = (uint8_t)(r < 0 ? 0 : r > 255 ? 255 : r);
            o[4 * x + 3] = 255;
        }
    }
    free(row);
}

/* the decoded 4:2:0 (b, malloc'd planes) into the BGRA buffer pb through VTPixelTransferSession, with the stream's colour */
static int transfer_bgra(NVGDecoder *s, const nvg_vt_buf *b, CVPixelBufferRef pb)
{
    if (!s->xfer && VTPixelTransferSessionCreate(NULL, &s->xfer) != noErr) { s->xfer = NULL; return -1; }
    const size_t w = CVPixelBufferGetWidth(pb), h = CVPixelBufferGetHeight(pb);
    void *base[2] = { b->plane[0], b->plane[1] };
    size_t pw[2] = { w, (w + 1) / 2 }, ph[2] = { h, (h + 1) / 2 }, bpr[2] = { b->stride[0], b->stride[1] };
    CVPixelBufferRef src = NULL;
    const OSType pf = s->pf == kCVPixelFormatType_420YpCbCr8BiPlanarFullRange ? kCVPixelFormatType_420YpCbCr8BiPlanarFullRange
                                                                               : kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange;
    /* the source on an IOSurface, as VideoToolbox's own pictures: a source on plain memory takes another route inside the
     * transfer, which is not bit-exact with it (K1 15-dic: up to 62 at colour edges; IOSurface source: 0) */
    if (!s->xfer_pool || s->xfer_w != w || s->xfer_h != h || s->xfer_pf != pf) {
        if (s->xfer_pool) { CVPixelBufferPoolRelease(s->xfer_pool); s->xfer_pool = NULL; }
        const void *k[] = { kCVPixelBufferPixelFormatTypeKey, kCVPixelBufferWidthKey, kCVPixelBufferHeightKey, kCVPixelBufferIOSurfacePropertiesKey };
        int32_t pfi = (int32_t)pf, wi = (int32_t)w, hi = (int32_t)h;
        CFNumberRef npf = CFNumberCreate(NULL, kCFNumberSInt32Type, &pfi), nw = CFNumberCreate(NULL, kCFNumberSInt32Type, &wi),
                    nh = CFNumberCreate(NULL, kCFNumberSInt32Type, &hi);
        CFDictionaryRef io = CFDictionaryCreate(NULL, NULL, NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        const void *val[] = { npf, nw, nh, io };
        CFDictionaryRef a = CFDictionaryCreate(NULL, k, val, 4, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        if (CVPixelBufferPoolCreate(NULL, NULL, a, &s->xfer_pool) != kCVReturnSuccess) s->xfer_pool = NULL;
        CFRelease(a); CFRelease(io); CFRelease(npf); CFRelease(nw); CFRelease(nh);
        s->xfer_w = (uint32_t)w; s->xfer_h = (uint32_t)h; s->xfer_pf = pf;
    }
    if (!s->xfer_pool || CVPixelBufferPoolCreatePixelBuffer(NULL, s->xfer_pool, &src) != kCVReturnSuccess) return -1;
    if (CVPixelBufferLockBaseAddress(src, 0)) { CVPixelBufferRelease(src); return -1; }
    for (int p = 0; p < 2; p++) {
        uint8_t *d = CVPixelBufferGetBaseAddressOfPlane(src, p); const size_t ds = CVPixelBufferGetBytesPerRowOfPlane(src, p);
        const size_t n = (p ? pw[1] * 2 : pw[0]) < ds ? (p ? pw[1] * 2 : pw[0]) : ds;
        for (size_t y = 0; y < ph[p]; y++) memcpy(d + y * ds, (const uint8_t *)base[p] + y * bpr[p], n);
    }
    CVPixelBufferUnlockBaseAddress(src, 0);
    if (s->colour) CVBufferSetAttachments(src, s->colour, kCVAttachmentMode_ShouldPropagate);
    const OSStatus e = VTPixelTransferSessionTransferImage(s->xfer, src, pb);
    CVPixelBufferRelease(src);
    if (e != noErr) { os_log_error(lg(), "BGRA transfer: %d (CPU conversion instead)", (int)e); return -1; }
    return 0;
}

static void deliver(void *ctx, nvg_vt_buf *b, uint64_t user, int status)
{
    NVGDecoder *s = ctx;
    CVPixelBufferRef pb = b->handle;
    const int conv = pb && CVPixelBufferGetPixelFormatType(pb) == kCVPixelFormatType_32BGRA;   /* acquired by the BGRA path */
    if (conv) {
        if (!status) {
            if (CVPixelBufferLockBaseAddress(pb, 0)) status = NVG_VT_ERR_ALLOCATION;
            else {
                CVPixelBufferUnlockBaseAddress(pb, 0);
                /* Apple's transfer, the one VideoToolbox uses when it converts our 4:2:0 in the client's pool: the same chroma
                 * filter and matrix to the bit (K1 15-dic: nv12_to_bgra's own filters left up to 86 of difference at colour
                 * edges, 2-5 % of channels > 3). nv12_to_bgra stays as the fallback. */
                if (transfer_bgra(s, b, pb)) {
                    if (CVPixelBufferLockBaseAddress(pb, 0)) status = NVG_VT_ERR_ALLOCATION;
                    else {
                        nv12_to_bgra(b, CVPixelBufferGetBaseAddress(pb), CVPixelBufferGetBytesPerRow(pb), (uint32_t)CVPixelBufferGetWidth(pb),
                                     (uint32_t)CVPixelBufferGetHeight(pb), s->pf == kCVPixelFormatType_420YpCbCr8BiPlanarFullRange, s->bt601);
                        CVPixelBufferUnlockBaseAddress(pb, 0);
                    }
                }
            }
        }
        free(b->plane[0]); b->plane[0] = b->plane[1] = NULL;
    } else if (pb) CVPixelBufferUnlockBaseAddress(pb, 0);
    if (pb && !status && s->colour) CVBufferSetAttachments(pb, s->colour, kCVAttachmentMode_ShouldPropagate);
    VTDecoderSessionEmitDecodedFrame(s->session, (NVGFrameRef)(uintptr_t)user, status, 0, status ? NULL : pb);
    if (!status) hold_picture(s, pb);
    if (pb) CFRelease(pb);
}

static CFDataRef copy_extradata(CMFormatDescriptionRef fd, CMVideoCodecType c)
{
    CFDictionaryRef atoms = CMFormatDescriptionGetExtension(fd, kCMFormatDescriptionExtension_SampleDescriptionExtensionAtoms);
    if (!atoms || CFGetTypeID(atoms) != CFDictionaryGetTypeID()) return NULL;
    CFStringRef key = c == kCMVideoCodecType_H264 ? CFSTR("avcC") : c == 'av01' ? CFSTR("av1C") : c == 'vp09' ? CFSTR("vpcC") : CFSTR("hvcC");
    CFTypeRef x = CFDictionaryGetValue(atoms, key);
    if (x && CFGetTypeID(x) == CFArrayGetTypeID() && CFArrayGetCount(x) > 0) x = CFArrayGetValueAtIndex(x, 0);
    return x && CFGetTypeID(x) == CFDataGetTypeID() ? CFRetain(x) : NULL;
}

/* AV1 and VP9 (decoded bit exact on the GPU: gpu/corpus, K1 12-dic). What the hardware path does not take is left to the next
 * decoder here, from the container's record: av1C byte 2 = tier, high_bitdepth, twelve_bit, mono_chrome, subsampling_x,
 * subsampling_y, ...; vpcC (version 1) byte 6 = bitDepth (4 bits), chromaSubsampling (3 bits: 0 and 1 are 4:2:0), fullRange. */
static OSStatus start_frame_codec(NVGDecoder *s)
{
    const uint8_t *x = CFDataGetBytePtr(s->extradata); const size_t n = (size_t)CFDataGetLength(s->extradata);
    int depth = 8, ok = 0;
    if (s->codec == 'av01') {
        ok = n >= 4 && (x[0] & 0x80) && !(x[2] & 0x20) && !(x[2] & 0x10) && (x[2] & 0x08) && (x[2] & 0x04);
        depth = (x[2] & 0x40) ? 10 : 8;
    } else {
        ok = n >= 8 && x[0] == 1 && (x[6] & 0x0e) >> 1 <= 1 && (x[6] >> 4) <= 10;
        depth = n >= 7 ? x[6] >> 4 : 8;
    }
    if (!ok) { os_log(lg(), "left to the next decoder: %s record not 4:2:0 up to 10 bits", s->codec == 'av01' ? "av1C" : "vpcC"); return NVG_VT_ERR_UNSUPPORTED; }
    nvg_vt_ops ops = { s, acquire, deliver, { NULL, host_keep, host_drop } };
    char why[256] = "";
    const int av1 = s->codec == 'av01';
    int e = nvg_vt_create(g_video, (uint32_t)s->codec, av1 ? x : NULL, av1 ? n : 0, &ops, &s->vt, why, sizeof why);
    if (e) os_log_error(lg(), "session refused (%d, %d-bit): %{public}s", e, depth, why);
    return e;
}

static OSStatus start_session(NVGObjectRef d, NVGSessionRef session, CMVideoFormatDescriptionRef fd)
{
    NVGDecoder *s = st(d);
    pthread_once(&g_once, open_video);
    if (!g_video) { os_log_error(lg(), "no GPU: %{public}s", g_why); return NVG_VT_ERR_MALFUNCTION; }
    s->session = session;
    s->codec = CMFormatDescriptionGetMediaSubType(fd);
    s->extradata = copy_extradata(fd, s->codec);
    if (s->colour) CFRelease(s->colour);
    s->colour = copy_colour(fd);
    CFTypeRef fr = CMFormatDescriptionGetExtension(fd, kCMFormatDescriptionExtension_FullRangeVideo);
    s->full = fr && CFGetTypeID(fr) == CFBooleanGetTypeID() && CFBooleanGetValue(fr);
    if (!s->extradata) return NVG_VT_ERR_UNSUPPORTED;                /* avcC/hvcC (length-prefixed samples), av1C, vpcC */
    if (s->codec == 'av01' || s->codec == 'vp09') return start_frame_codec(s);
    nvg_vt_ops ops = { s, acquire, deliver, { NULL, host_keep, host_drop } };
    char why[256] = "";
    /* Refused here, VideoToolbox gives the session to its next decoder (K1 12-dic); refused at a picture, the video breaks. So
     * what this decoder cannot finish is refused now: interlaced H.264 may bring field pictures at any point.
     * NVGVIDEO_INTERLACED=1 takes it (MBAFF is bit exact on the GPU: the corpus). */
    nvg_vdec_traits t;
    const char *il = getenv("NVGVIDEO_INTERLACED");
    int e = nvg_vdec_probe_traits(g_video, s->codec == kCMVideoCodecType_H264 ? NVG_VCODEC_H264 : NVG_VCODEC_H265,
                                  CFDataGetBytePtr(s->extradata), (size_t)CFDataGetLength(s->extradata), 0, &t, why, sizeof why);
    if (!e && (t.chroma != 1 || t.monochrome || (t.interlaced && !(il && il[0] == '1')))) {
        os_log(lg(), "left to the next decoder: chroma %d%s%s", t.chroma, t.monochrome ? ", monochrome" : "", t.interlaced ? ", interlaced" : "");
        return NVG_VT_ERR_UNSUPPORTED;
    }
    if (!e) e = nvg_vt_create(g_video, (uint32_t)s->codec, CFDataGetBytePtr(s->extradata), (size_t)CFDataGetLength(s->extradata), &ops, &s->vt, why, sizeof why);
    if (e) os_log_error(lg(), "session refused (%d): %{public}s", e, why);
    return e;
}

static OSStatus decode_frame(NVGObjectRef d, NVGFrameRef frame, CMSampleBufferRef sb, VTDecodeFrameFlags flags, VTDecodeInfoFlags *info)
{
    NVGDecoder *s = st(d);
    if (info) *info = 0;
    CMBlockBufferRef bb = CMSampleBufferGetDataBuffer(sb);
    size_t n = bb ? CMBlockBufferGetDataLength(bb) : 0;
    char *p = NULL; uint8_t *copy = NULL;
    if (!n) return VTDecoderSessionEmitDecodedFrame(s->session, frame, NVG_VT_ERR_BAD_DATA, 0, NULL), NVG_VT_OK;
    if (!CMBlockBufferIsRangeContiguous(bb, 0, n) || CMBlockBufferGetDataPointer(bb, 0, NULL, NULL, &p)) {
        copy = malloc(n);
        if (!copy || CMBlockBufferCopyDataBytes(bb, 0, n, copy)) { free(copy); return NVG_VT_ERR_ALLOCATION; }
        p = (char *)copy;
    }
    char why[256] = "";
    uint64_t hf0 = 0, hf = 0, hm = 0;
    nvg_vt_host_stats(s->vt, &hf0, &hm);
    int e = nvg_vt_decode(s->vt, (const uint8_t *)p, n, (uint64_t)(uintptr_t)frame, why, sizeof why);
    nvg_vt_host_stats(s->vt, &hf, &hm);
    if (!hf0 && hf) os_log(lg(), "host: first frame written into the buffer's pages (NVGVIDEO_HOST)");
    free(copy);
    if (e) {                                             /* this frame never reached the DPB: report it here */
        os_log_error(lg(), "decode (%d): %{public}s", e, why);
        VTDecoderSessionEmitDecodedFrame(s->session, frame, e, 0, NULL);
    } else if (!(flags & kVTDecodeFrame_EnableTemporalProcessing)) {
        /* Without that flag the client may not feed another sample until this one's frame is out (Chrome reorders by
         * itself and caps what it has in flight: H.264 in Brave decoded no frame at all, 25-dic). Nothing is held back:
         * the DPB's pictures waiting for output go now, the references stay. */
        e = nvg_vt_finish(s->vt, why, sizeof why);
        if (e) os_log_error(lg(), "output (%d): %{public}s", e, why);
    }
    return NVG_VT_OK;
}

static OSStatus finish_delayed_frames(NVGObjectRef d)
{
    NVGDecoder *s = st(d); char why[256] = "";
    return s->vt ? nvg_vt_finish(s->vt, why, sizeof why) : NVG_VT_OK;
}

static OSStatus copy_supported_property_dictionary(NVGObjectRef d, CFDictionaryRef *out)
{
    (void)d;
    /* VideoToolbox asks the decoder only for the properties listed here */
    const void *ik[] = { kVTPropertyTypeKey, kVTPropertyReadWriteStatusKey }, *iv[] = { kVTPropertyType_Boolean, kVTPropertyReadWriteStatus_ReadOnly };
    CFDictionaryRef ro = CFDictionaryCreate(NULL, ik, iv, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    const void *nk[] = { kVTPropertyTypeKey, kVTPropertyReadWriteStatusKey }, *nv[] = { kVTPropertyType_Number, kVTPropertyReadWriteStatus_ReadOnly };
    CFDictionaryRef nro = CFDictionaryCreate(NULL, nk, nv, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    if (!ro || !nro) { if (ro) CFRelease(ro); if (nro) CFRelease(nro); return NVG_VT_ERR_ALLOCATION; }
    const void *k[] = { kVTDecompressionPropertyKey_UsingHardwareAcceleratedVideoDecoder, CFSTR("MaxDecoderPixelRate") }, *v[] = { ro, nro };
    *out = CFDictionaryCreate(NULL, k, v, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFRelease(ro); CFRelease(nro);
    return *out ? NVG_VT_OK : NVG_VT_ERR_ALLOCATION;
}

static Boolean can_accept_format_description(NVGObjectRef d, CMFormatDescriptionRef fd)
{
    NVGDecoder *s = st(d);
    if (CMFormatDescriptionGetMediaSubType(fd) != s->codec) return false;
    CFDataRef x = copy_extradata(fd, s->codec);
    Boolean same = x && s->extradata && CFEqual(x, s->extradata);
    if (x) CFRelease(x);
    return same;
}

static void finalize(NVGObjectRef o)
{
    NVGDecoder *s = st_base(o);
    uint64_t hf = 0, hm = 0;
    nvg_vt_host_stats(s->vt, &hf, &hm);
    if (hf || hm) os_log(lg(), "host: %llu frames into the buffer's pages, %llu moved", (unsigned long long)hf, (unsigned long long)hm);
    nvg_vt_destroy(s->vt); s->vt = NULL;
    if (s->extradata) CFRelease(s->extradata);
    if (s->colour) CFRelease(s->colour);
    if (s->own_pool) CVPixelBufferPoolRelease(s->own_pool);
    if (s->xfer) { VTPixelTransferSessionInvalidate(s->xfer); CFRelease(s->xfer); }
    if (s->xfer_pool) CVPixelBufferPoolRelease(s->xfer_pool);
    hold_release_all(s);
    pthread_mutex_destroy(&s->held_lock);
}

static CFStringRef copy_debug_description(NVGObjectRef o) { (void)o; return CFStringCreateWithCString(NULL, "<NVGVideoDecoder>", kCFStringEncodingUTF8); }
/* V2: the pixel rate this decoder announces (MaxDecoderPixelRate: Screen Sharing's high-performance mode asks for it). 4K at
 * 60 frames a second (QuickTime and avplay play 3840x2160 at 60 on the RTX 5050, K1 14-dic); NVGVIDEO_MAX_DECODER_PIXEL_RATE sets it. */
static int64_t max_decoder_pixel_rate(void)
{
    const char *e = getenv("NVGVIDEO_MAX_DECODER_PIXEL_RATE"); char *end = NULL;
    long long v = e ? strtoll(e, &end, 10) : 0;
    return v > 0 && end && !*end ? (int64_t)v : (int64_t)3840 * 2160 * 60;
}

static OSStatus copy_property(NVGObjectRef o, CFStringRef k, CFAllocatorRef a, void *out)
{
    (void)o;
    if (!out || !k) return NVG_ERR_VALUE_NOT_AVAILABLE;
    if (CFEqual(k, CFSTR("MaxDecoderPixelRate"))) {
        int64_t r = max_decoder_pixel_rate();
        *(CFTypeRef *)out = CFNumberCreate(a, kCFNumberSInt64Type, &r);
        return *(CFTypeRef *)out ? NVG_VT_OK : NVG_VT_ERR_ALLOCATION;
    }
    if (!CFEqual(k, kVTDecompressionPropertyKey_UsingHardwareAcceleratedVideoDecoder)) return NVG_ERR_VALUE_NOT_AVAILABLE;
    *(CFTypeRef *)out = CFRetain(kCFBooleanTrue);       /* the caller releases it */
    return NVG_VT_OK;
}
static OSStatus set_property(NVGObjectRef o, CFStringRef k, CFTypeRef v) { (void)o; (void)k; (void)v; return NVG_ERR_VALUE_NOT_AVAILABLE; }

static const NVGBaseClass g_base = { 1, sizeof(NVGDecoder), NULL, NULL, finalize, copy_debug_description, copy_property, set_property, NULL, NULL };
static const NVGDecoderClass g_decoder = { 3, start_session, decode_frame, copy_supported_property_dictionary, NULL, NULL,
                                           can_accept_format_description, finish_delayed_frames, NULL, NULL, NULL, NULL };
static const NVGVTable g_vtable = { NULL, &g_base, &g_decoder };

__attribute__((visibility("default")))
OSStatus NVGVideoDecoder_CreateInstance(FourCharCode codec, CFAllocatorRef alloc, NVGObjectRef *out)
{
    (void)codec;
    NVGObjectRef o = NULL;
    OSStatus e = CMDerivedObjectCreate(alloc, &g_vtable, VTVideoDecoderGetClassID(), &o);
    if (e) return e;
    NVGDecoder *s = CMBaseObjectGetDerivedStorage(o);
    memset(s, 0, sizeof *s);
    pthread_mutex_init(&s->held_lock, NULL);
    s->hold = hold_for_process();
    *out = o;
    return NVG_VT_OK;
}

/* In-process registration. VideoToolbox lists a bundle of /Library/Video/Plug-Ins only when Apple signed it (CoreMedia checks each
 * one against Apple's code requirement: K1 12-dic, -12906 and not in VTCopyVideoDecoderList), so whoever loads this library registers it. */
extern OSStatus VTRegisterVideoDecoderWithInfo(FourCharCode, CFDictionaryRef, void *factory);

__attribute__((visibility("default")))
OSStatus NVGVideoDecoder_Register(void)
{
    static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
    static const struct { FourCharCode codec; CFStringRef id; } c[] = {
        { 'avc1', CFSTR("org.xnu-nvg.nvgvideo.decoder.avc1") }, { 'hvc1', CFSTR("org.xnu-nvg.nvgvideo.decoder.hvc1") }, { 'hev1', CFSTR("org.xnu-nvg.nvgvideo.decoder.hev1") },
        { 'av01', CFSTR("org.xnu-nvg.nvgvideo.decoder.av01") }, { 'vp09', CFSTR("org.xnu-nvg.nvgvideo.decoder.vp09") } };
    static unsigned done;                                   /* codecs registered; a second call adds nothing */
    OSStatus e = NVG_VT_OK;
    pthread_mutex_lock(&m);
    /* VTRating 400, as Apple's hardware decoders (census plugins.json); at 100 VideoToolbox took its H.264 software decoder (200)
     * whenever an app did not require hardware (K1 12-dic: HEVC, AV1 and VP9 came here, H.264 did not). */
    CFNumberRef rating = num(400);
    for (; !e && done < sizeof c / sizeof *c; done += !e) {
        const void *k[] = { CFSTR("CMClassImplementationID"), CFSTR("CMClassImplementationName"), CFSTR("VTIsHardwareAccelerated"), CFSTR("VTRating") };
        const void *v[] = { c[done].id, CFSTR("NVGVideo H.264/HEVC/AV1/VP9 (Vulkan Video)"), kCFBooleanTrue, rating };
        CFDictionaryRef info = CFDictionaryCreate(NULL, k, v, 4, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        e = VTRegisterVideoDecoderWithInfo(c[done].codec, info, (void *)NVGVideoDecoder_CreateInstance);
        CFRelease(info);
    }
    CFRelease(rating);
    pthread_mutex_unlock(&m);
    if (e) os_log_error(lg(), "VTRegisterVideoDecoderWithInfo: %d", (int)e);
    return e;
}
