/* NVGVideo's VideoToolbox encoders: H.264, HEVC and AV1 on the GPU's encoder (nvg_venc.c over VK_KHR_video_encode_*).
 * GPL-3.0-only. Registered in-process next to the decoders (NVGVideoEncoder_Register, called by NVGMetal).
 * The encoder ABI, as VideoToolbox's own encoders and its exports show it on 24H241 (../macos-24H241): a CMDerivedObject of
 * class VTVideoEncoderGetClassID with a 24-byte vtable {0, CMBaseClass *, VTVideoEncoderClass *}; the encoder class (packed to
 * 4 bytes) is version 1 with startSession, encodeFrame, completeFrames and copySupportedPropertyDictionary. Nothing here is
 * Apple's code. What it hands over (length-prefixed samples, avcC/hvcC/av1C) is nvg_vtenc.c, host-tested against FFmpeg.
 * IPPP with no reordering: every frame is encoded and emitted inside encodeFrame, in order. */
#include <CoreFoundation/CoreFoundation.h>
#include <CoreMedia/CoreMedia.h>
#include <CoreVideo/CoreVideo.h>
#include <VideoToolbox/VideoToolbox.h>
#include <dispatch/dispatch.h>
#include <os/log.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include "../nvg_video.h"
#include "../nvg_vtenc.h"

typedef struct NVGOpaqueObject *NVGObjectRef;
typedef struct NVGOpaqueEncSession *NVGEncSessionRef;
typedef struct NVGOpaqueEncFrame *NVGEncFrameRef;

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
} NVGEncBaseClass;
typedef struct {
    uint32_t version;                                   /* 1 */
    OSStatus (*start_session)(NVGObjectRef, NVGEncSessionRef, CMVideoDimensions);
    OSStatus (*encode_frame)(NVGObjectRef, NVGEncFrameRef, CVImageBufferRef, CMTime, CMTime, CFDictionaryRef, VTEncodeInfoFlags *);
    OSStatus (*complete_frames)(NVGObjectRef, CMTime);
    OSStatus (*copy_supported_property_dictionary)(NVGObjectRef, CFDictionaryRef *);
    void *reserved[8];
} NVGEncoderClass;
typedef struct { void *reserved; const NVGEncBaseClass *base; const NVGEncoderClass *encoder; } NVGEncVTable;
#pragma pack(pop)

extern const void *VTVideoEncoderGetClassID(void);
extern NVGObjectRef VTVideoEncoderGetCMBaseObject(NVGObjectRef);
extern OSStatus CMDerivedObjectCreate(CFAllocatorRef, const void *vtable, const void *class_id, NVGObjectRef *out);
extern void *CMBaseObjectGetDerivedStorage(NVGObjectRef);
extern OSStatus VTEncoderSessionEmitEncodedFrame(NVGEncSessionRef, NVGEncFrameRef, OSStatus, VTEncodeInfoFlags, CMSampleBufferRef);
extern OSStatus VTEncoderSessionSetPixelBufferAttributes(NVGEncSessionRef, CFDictionaryRef);
extern OSStatus VTRegisterVideoEncoderWithInfo(FourCharCode, CFDictionaryRef, void *factory);
extern nvg_video *NVGVideoPlugin_Video(const char **why);   /* NVGVideoDecoder.c */

#define NVG_VT_OK_ENC 0
#define ERR_NOT_AVAILABLE (-12900)                      /* kVTPropertyNotSupportedErr */
#define ERR_MALFUNCTION (-12911)                        /* kVTVideoEncoderMalfunctionErr */
#define ERR_NOT_FOUND (-12908)                          /* kVTCouldNotFindVideoEncoderErr */
#define ERR_PARAM (-12902)                              /* kVTParameterErr */
#define ERR_ALLOC (-12904)                              /* kVTAllocationFailedErr */
#define ERR_PIXEL (-12905)                              /* kVTPixelTransferNotSupportedErr */

static os_log_t lg(void) { static os_log_t l; static dispatch_once_t o; dispatch_once(&o, ^{ l = os_log_create("org.xnu-nvg.nvgvideo", "encoder"); }); return l; }

/* The pixel rate this encoder announces (MaxEncoderPixelRate: Screen Sharing's high-performance mode asks for it). 1080p at
 * 60 frames a second until a K1 measures more; NVGVIDEO_MAX_ENCODER_PIXEL_RATE sets it. */
static int64_t max_encoder_pixel_rate(void)
{
    const char *e = getenv("NVGVIDEO_MAX_ENCODER_PIXEL_RATE"); char *end = NULL;
    long long v = e ? strtoll(e, &end, 10) : 0;
    return v > 0 && end && !*end ? (int64_t)v : (int64_t)1920 * 1080 * 60;
}

/* encoders of one process share the GPU's encode queue (nvg_venc waits on it without a lock): one picture at a time */
static pthread_mutex_t g_encode = PTHREAD_MUTEX_INITIALIZER;

typedef struct {
    NVGEncSessionRef session;
    int codec;                                          /* NVG_VCODEC_* */
    FourCharCode cc;                                    /* avc1 / hvc1 / av01 */
    int32_t w, h;
    int ten;                                            /* HEVC Main 10 / AV1 10-bit asked for */
    int h264_main;                                      /* H.264 Main asked for (screencapture -v): no 8x8 transform */
    /* properties, as the client set them */
    int64_t bitrate, max_rate;                          /* AverageBitRate; DataRateLimits' first pair as bit/s */
    int cbr, realtime, low_latency;
    double quality;                                     /* Quality 0..1, < 0 = not set */
    int32_t key_interval;                               /* MaxKeyFrameInterval (frames) */
    double key_seconds;                                 /* MaxKeyFrameIntervalDuration */
    double fps;                                         /* ExpectedFrameRate, else from the first frame's duration */
    int dirty;                                          /* a property changed: a new encoder at the next key frame */
    nvg_venc *enc;
    CMFormatDescriptionRef fmt;
    uint8_t *sample; size_t sample_cap;
    uint64_t frames;
} NVGEncoder;

static NVGEncoder *est(NVGObjectRef e) { return CMBaseObjectGetDerivedStorage(VTVideoEncoderGetCMBaseObject(e)); }
static NVGEncoder *est_base(NVGObjectRef o) { return CMBaseObjectGetDerivedStorage(o); }

static double num_of(CFTypeRef v, double dflt)
{
    double d = dflt;
    if (v && CFGetTypeID(v) == CFNumberGetTypeID()) CFNumberGetValue(v, kCFNumberDoubleType, &d);
    return d;
}
static int bool_of(CFTypeRef v) { return v && CFGetTypeID(v) == CFBooleanGetTypeID() && CFBooleanGetValue(v); }

static void drop_encoder(NVGEncoder *s)
{
    if (s->enc) { pthread_mutex_lock(&g_encode); nvg_venc_destroy(s->enc); pthread_mutex_unlock(&g_encode); s->enc = NULL; }
    if (s->fmt) { CFRelease(s->fmt); s->fmt = NULL; }
}

static void finalize(NVGObjectRef o)
{
    NVGEncoder *s = est_base(o);
    drop_encoder(s);
    free(s->sample);
}
static CFStringRef copy_debug_description(NVGObjectRef o) { (void)o; return CFStringCreateWithCString(NULL, "<NVGVideoEncoder>", kCFStringEncodingUTF8); }

/* ProfileLevel: what nvg_venc writes. H.264 High (CABAC, 8x8 transform) or Main (CABAC, no 8x8 transform) at any level;
 * HEVC Main or Main 10; AV1 Main. Baseline needs CAVLC, which this encoder does not write. */
static int profile_ok(NVGEncoder *s, CFTypeRef v, int *ten, int *main)
{
    if (!v || CFGetTypeID(v) != CFStringGetTypeID()) return 0;
    char p[96] = ""; CFStringGetCString(v, p, sizeof p, kCFStringEncodingUTF8);
    *ten = 0; *main = 0;
    if (s->codec == NVG_VCODEC_H264) {
        if (!strncmp(p, "H264_Main_", 10)) { *main = 1; return 1; }
        return !strncmp(p, "H264_High_", 10) && strncmp(p, "H264_High422", 12) && strncmp(p, "H264_High444", 12);
    }
    if (s->codec == NVG_VCODEC_H265) { if (!strcmp(p, "HEVC_Main10_AutoLevel")) { *ten = 1; return 1; } return !strcmp(p, "HEVC_Main_AutoLevel"); }
    return 0;                                           /* AV1 has no ProfileLevel in VideoToolbox */
}

/* the source buffers: NV12 (or P010 for 10 bits), as nvg_venc reads them; VideoToolbox converts what the client gives.
 * Announced in start_session, as the reference driver's encoder does (the client asks for the session's pixel buffers before the
 * first frame), and again when ProfileLevel changes the bit depth. */
static void set_source_attributes(NVGEncoder *s)
{
    if (!s->session) return;
    int32_t pfs[2] = { (int32_t)(s->ten ? kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange : kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange),
                       (int32_t)(s->ten ? kCVPixelFormatType_420YpCbCr10BiPlanarFullRange : kCVPixelFormatType_420YpCbCr8BiPlanarFullRange) };
    CFNumberRef p0 = CFNumberCreate(NULL, kCFNumberSInt32Type, &pfs[0]), p1 = CFNumberCreate(NULL, kCFNumberSInt32Type, &pfs[1]);
    CFNumberRef nw = CFNumberCreate(NULL, kCFNumberSInt32Type, &s->w), nh = CFNumberCreate(NULL, kCFNumberSInt32Type, &s->h);
    const void *pv[] = { p0, p1 };
    CFArrayRef pa = CFArrayCreate(NULL, pv, 2, &kCFTypeArrayCallBacks);
    CFDictionaryRef ios = CFDictionaryCreate(NULL, NULL, NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    const void *k[] = { kCVPixelBufferPixelFormatTypeKey, kCVPixelBufferWidthKey, kCVPixelBufferHeightKey, kCVPixelBufferIOSurfacePropertiesKey, kCVPixelBufferMetalCompatibilityKey };
    const void *v[] = { pa, nw, nh, ios, kCFBooleanTrue };
    CFDictionaryRef a = CFDictionaryCreate(NULL, k, v, 5, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    OSStatus e = VTEncoderSessionSetPixelBufferAttributes(s->session, a);
    CFRelease(a); CFRelease(ios); CFRelease(pa); CFRelease(p0); CFRelease(p1); CFRelease(nw); CFRelease(nh);
    if (e) os_log_error(lg(), "source attributes: %d", (int)e);
}

static OSStatus set_property(NVGObjectRef o, CFStringRef k, CFTypeRef v)
{
    NVGEncoder *s = est_base(o);
    if (!k) return ERR_PARAM;
    int ten = 0, main = 0;
    if (CFEqual(k, kVTCompressionPropertyKey_AverageBitRate)) s->bitrate = (int64_t)num_of(v, 0);
    else if (CFEqual(k, kVTCompressionPropertyKey_ConstantBitRate)) { s->bitrate = (int64_t)num_of(v, 0); s->cbr = s->bitrate > 0; }
    else if (CFEqual(k, kVTCompressionPropertyKey_DataRateLimits)) {
        /* [bytes, seconds, ...]: the first pair caps the rate */
        s->max_rate = 0;
        if (v && CFGetTypeID(v) == CFArrayGetTypeID() && CFArrayGetCount(v) >= 2) {
            double bytes = num_of(CFArrayGetValueAtIndex(v, 0), 0), secs = num_of(CFArrayGetValueAtIndex(v, 1), 0);
            if (bytes > 0 && secs > 0) s->max_rate = (int64_t)(bytes * 8 / secs);
        }
    }
    else if (CFEqual(k, kVTCompressionPropertyKey_Quality)) s->quality = num_of(v, -1);
    else if (CFEqual(k, kVTCompressionPropertyKey_MaxKeyFrameInterval)) s->key_interval = (int32_t)num_of(v, 0);
    else if (CFEqual(k, kVTCompressionPropertyKey_MaxKeyFrameIntervalDuration)) s->key_seconds = num_of(v, 0);
    else if (CFEqual(k, kVTCompressionPropertyKey_ExpectedFrameRate)) s->fps = num_of(v, 0);
    else if (CFEqual(k, kVTCompressionPropertyKey_RealTime)) s->realtime = bool_of(v);
    else if (CFEqual(k, kVTVideoEncoderSpecification_EnableLowLatencyRateControl)) s->low_latency = bool_of(v);
    else if (CFEqual(k, kVTCompressionPropertyKey_AllowFrameReordering)) { if (bool_of(v)) os_log(lg(), "AllowFrameReordering asked: this encoder writes no B pictures"); return NVG_VT_OK_ENC; }
    else if (CFEqual(k, kVTCompressionPropertyKey_ProfileLevel)) {
        if (!profile_ok(s, v, &ten, &main)) { os_log(lg(), "ProfileLevel %{public}@ not written", v); return ERR_NOT_AVAILABLE; }
        const int depth_changed = ten != s->ten;
        s->ten = ten; s->h264_main = main;
        if (depth_changed) set_source_attributes(s);
    }
    else if (CFEqual(k, kVTCompressionPropertyKey_H264EntropyMode)) {
        if (v && CFEqual(v, kVTH264EntropyMode_CAVLC)) return ERR_NOT_AVAILABLE;   /* CABAC only */
        return NVG_VT_OK_ENC;
    }
    else if (CFEqual(k, kVTCompressionPropertyKey_AllowTemporalCompression)) { if (v && !bool_of(v)) s->key_interval = 1; }
    else { os_log(lg(), "property %{public}@ not supported", k); return ERR_NOT_AVAILABLE; }
    s->dirty = 1;
    return NVG_VT_OK_ENC;
}

static CFNumberRef cfnum64(CFAllocatorRef a, int64_t v) { return CFNumberCreate(a, kCFNumberSInt64Type, &v); }

static OSStatus copy_property(NVGObjectRef o, CFStringRef k, CFAllocatorRef a, void *out)
{
    NVGEncoder *s = est_base(o);
    CFTypeRef v = NULL;
    if (!out || !k) return ERR_PARAM;
    if (CFEqual(k, kVTCompressionPropertyKey_UsingHardwareAcceleratedVideoEncoder)) v = CFRetain(kCFBooleanTrue);
    else if (CFEqual(k, CFSTR("MaxEncoderPixelRate"))) v = cfnum64(a, max_encoder_pixel_rate());
    else if (CFEqual(k, kVTCompressionPropertyKey_AverageBitRate)) v = cfnum64(a, s->bitrate);
    else if (CFEqual(k, kVTCompressionPropertyKey_MaxKeyFrameInterval)) v = cfnum64(a, s->key_interval);
    else if (CFEqual(k, kVTCompressionPropertyKey_ExpectedFrameRate)) v = cfnum64(a, (int64_t)s->fps);
    else if (CFEqual(k, kVTCompressionPropertyKey_RealTime)) v = CFRetain(s->realtime ? kCFBooleanTrue : kCFBooleanFalse);
    else if (CFEqual(k, kVTVideoEncoderSpecification_EnableLowLatencyRateControl)) v = CFRetain(s->low_latency ? kCFBooleanTrue : kCFBooleanFalse);
    else if (CFEqual(k, kVTCompressionPropertyKey_AllowFrameReordering)) v = CFRetain(kCFBooleanFalse);
    else if (CFEqual(k, kVTCompressionPropertyKey_ProfileLevel) && s->codec != NVG_VCODEC_AV1)
        v = CFRetain(s->codec == NVG_VCODEC_H264 ? (s->h264_main ? kVTProfileLevel_H264_Main_AutoLevel : kVTProfileLevel_H264_High_AutoLevel) : s->ten ? kVTProfileLevel_HEVC_Main10_AutoLevel : kVTProfileLevel_HEVC_Main_AutoLevel);
    else return ERR_NOT_AVAILABLE;
    if (!v) return ERR_ALLOC;
    *(CFTypeRef *)out = v;                              /* the caller releases it */
    return NVG_VT_OK_ENC;
}

static CFDictionaryRef prop(CFStringRef type, CFStringRef rw)
{
    const void *k[] = { kVTPropertyTypeKey, kVTPropertyReadWriteStatusKey }, *v[] = { type, rw };
    return CFDictionaryCreate(NULL, k, v, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
}

static OSStatus copy_supported_property_dictionary(NVGObjectRef e, CFDictionaryRef *out)
{
    NVGEncoder *s = est(e);
    CFMutableDictionaryRef d = CFDictionaryCreateMutable(NULL, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFDictionaryRef n = prop(kVTPropertyType_Number, kVTPropertyReadWriteStatus_ReadWrite), b = prop(kVTPropertyType_Boolean, kVTPropertyReadWriteStatus_ReadWrite);
    CFDictionaryRef en = prop(kVTPropertyType_Enumeration, kVTPropertyReadWriteStatus_ReadWrite), ro = prop(kVTPropertyType_Boolean, kVTPropertyReadWriteStatus_ReadOnly);
    CFDictionaryRef nro = prop(kVTPropertyType_Number, kVTPropertyReadWriteStatus_ReadOnly);
    if (!d || !n || !b || !en || !ro || !nro) return ERR_ALLOC;
    const CFStringRef nums[] = { kVTCompressionPropertyKey_AverageBitRate, kVTCompressionPropertyKey_ConstantBitRate, kVTCompressionPropertyKey_Quality,
                                 kVTCompressionPropertyKey_MaxKeyFrameInterval, kVTCompressionPropertyKey_MaxKeyFrameIntervalDuration,
                                 kVTCompressionPropertyKey_ExpectedFrameRate };
    for (size_t i = 0; i < sizeof nums / sizeof *nums; i++) CFDictionarySetValue(d, nums[i], n);
    const CFStringRef bools[] = { kVTCompressionPropertyKey_RealTime, kVTCompressionPropertyKey_AllowFrameReordering,
                                  kVTCompressionPropertyKey_AllowTemporalCompression, kVTVideoEncoderSpecification_EnableLowLatencyRateControl };
    for (size_t i = 0; i < sizeof bools / sizeof *bools; i++) CFDictionarySetValue(d, bools[i], b);
    CFDictionarySetValue(d, kVTCompressionPropertyKey_DataRateLimits, en);
    if (s->codec != NVG_VCODEC_AV1) CFDictionarySetValue(d, kVTCompressionPropertyKey_ProfileLevel, en);
    if (s->codec == NVG_VCODEC_H264) CFDictionarySetValue(d, kVTCompressionPropertyKey_H264EntropyMode, en);
    CFDictionarySetValue(d, kVTCompressionPropertyKey_UsingHardwareAcceleratedVideoEncoder, ro);
    CFDictionarySetValue(d, CFSTR("MaxEncoderPixelRate"), nro);
    CFRelease(n); CFRelease(b); CFRelease(en); CFRelease(ro); CFRelease(nro);
    *out = d;
    return NVG_VT_OK_ENC;
}

static OSStatus start_session(NVGObjectRef e, NVGEncSessionRef session, CMVideoDimensions dims)
{
    NVGEncoder *s = est(e);
    const char *why = "";
    nvg_video *v = NVGVideoPlugin_Video(&why);
    if (!v) { os_log_error(lg(), "no GPU: %{public}s", why); return ERR_NOT_FOUND; }
    const nvg_video_enc_info *ci = &nvg_video_get_info(v)->enc[s->codec == NVG_VCODEC_H264 ? 0 : s->codec == NVG_VCODEC_H265 ? 1 : 2];
    if (!ci->implemented || !ci->in_queue || !ci->probed || (uint32_t)dims.width > ci->max_width || (uint32_t)dims.height > ci->max_height ||
        (uint32_t)dims.width < ci->min_width || (uint32_t)dims.height < ci->min_height || (dims.width & 1) || (dims.height & 1)) {
        os_log(lg(), "%dx%d left to the next encoder (the GPU encodes %ux%u..%ux%u, even sizes)", dims.width, dims.height,
               ci->min_width, ci->min_height, ci->max_width, ci->max_height);
        return ERR_NOT_FOUND;
    }
    s->session = session; s->w = dims.width; s->h = dims.height;
    set_source_attributes(s);
    os_log(lg(), "%dx%d session started", s->w, s->h);
    return NVG_VT_OK_ENC;
}

static OSStatus open_encoder(NVGEncoder *s, CMTime duration)
{
    const char *gw = "";
    nvg_video *v = NVGVideoPlugin_Video(&gw);
    if (!v) return ERR_MALFUNCTION;
    if (s->fps <= 0 && CMTIME_IS_NUMERIC(duration) && CMTimeGetSeconds(duration) > 0) s->fps = 1.0 / CMTimeGetSeconds(duration);
    const double fps = s->fps > 0 ? s->fps : 30;
    const nvg_video_enc_info *ci = &nvg_video_get_info(v)->enc[s->codec == NVG_VCODEC_H264 ? 0 : s->codec == NVG_VCODEC_H265 ? 1 : 2];
    nvg_venc_config c = { 0 };
    c.codec = s->codec; c.width = (uint32_t)s->w; c.height = (uint32_t)s->h; c.bit_depth = s->ten ? 10 : 8; c.h264_main = s->codec == NVG_VCODEC_H264 && s->h264_main;
    c.fps_num = (uint32_t)(fps * 1000 + 0.5); c.fps_den = 1000;
    c.num_refs = 1;
    /* a key frame every MaxKeyFrameInterval frames, or every MaxKeyFrameIntervalDuration seconds (the shorter); none set: the
     * encoder's maximum */
    uint32_t period = s->key_interval > 0 ? (uint32_t)s->key_interval : 0;
    if (s->key_seconds > 0) { uint32_t p = (uint32_t)(s->key_seconds * fps + 0.5); if (p < 1) p = 1; if (!period || p < period) period = p; }
    c.idr_period = period;
    /* rate: CBR for ConstantBitRate (or low-latency real time with a bitrate), VBR for AverageBitRate (capped by DataRateLimits),
     * else constant QP from Quality (0..1; 26 / 128 when not set). A mode the driver does not list falls back to the next. */
    const uint32_t cbr = 1u << 1, vbr = 1u << 2;                     /* VK_VIDEO_ENCODE_RATE_CONTROL_MODE_{CBR,VBR}_BIT_KHR */
    if (s->bitrate > 0) {
        int want = s->cbr || (s->low_latency && s->realtime) ? 1 : 2;
        if (want == 2 && !(ci->rate_control_modes & vbr)) want = 1;
        if (want == 1 && !(ci->rate_control_modes & cbr)) want = ci->rate_control_modes & vbr ? 2 : 0;
        c.rate_control = want; c.bitrate = (uint64_t)s->bitrate; c.max_bitrate = want == 2 && s->max_rate > s->bitrate ? (uint64_t)s->max_rate : 0;
    }
    if (!c.rate_control) {
        const double q = s->quality >= 0 && s->quality <= 1 ? s->quality : -1;
        if (s->codec == NVG_VCODEC_AV1) c.qp = q < 0 ? 128 : (int)(255 - q * 235);
        else c.qp = q < 0 ? 26 : (int)(51 - q * 41);
        if (c.qp < ci->min_qp) c.qp = ci->min_qp;
        if (ci->max_qp > 0 && c.qp > ci->max_qp) c.qp = ci->max_qp;
        if (c.qp < 1) c.qp = 1;
    }
    char why[256] = "";
    pthread_mutex_lock(&g_encode);
    int rc = nvg_venc_create(v, &c, &s->enc, why, sizeof why);
    pthread_mutex_unlock(&g_encode);
    if (rc) { os_log_error(lg(), "encoder %dx%d refused (%d): %{public}s", s->w, s->h, rc, why); s->enc = NULL; return ERR_MALFUNCTION; }
    /* the format description, from the parameter sets the driver wrote */
    const uint8_t *hdr = NULL; size_t hn = 0;
    nvg_venc_headers(s->enc, &hdr, &hn);
    OSStatus e;
    if (s->codec == NVG_VCODEC_AV1) {
        uint8_t rec[512]; size_t rl = nvg_vtenc_av1c(hdr, hn, rec, sizeof rec);
        if (!rl) { os_log_error(lg(), "no AV1 sequence header"); return ERR_MALFUNCTION; }
        CFDataRef av1c = CFDataCreate(NULL, rec, (CFIndex)rl);
        const void *ak[] = { CFSTR("av1C") }, *av[] = { av1c };
        CFDictionaryRef atoms = CFDictionaryCreate(NULL, ak, av, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        const void *xk[] = { kCMFormatDescriptionExtension_SampleDescriptionExtensionAtoms }, *xv[] = { atoms };
        CFDictionaryRef ext = CFDictionaryCreate(NULL, xk, xv, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        e = CMVideoFormatDescriptionCreate(NULL, 'av01', s->w, s->h, ext, &s->fmt);
        CFRelease(ext); CFRelease(atoms); CFRelease(av1c);
    } else {
        const uint8_t *ps[3]; size_t pl[3];
        int np = nvg_vtenc_param_sets(s->codec, hdr, hn, ps, pl, 3);
        if (np != (s->codec == NVG_VCODEC_H264 ? 2 : 3)) { os_log_error(lg(), "%d parameter sets from the driver", np); return ERR_MALFUNCTION; }
        e = s->codec == NVG_VCODEC_H264 ? CMVideoFormatDescriptionCreateFromH264ParameterSets(NULL, 2, ps, pl, 4, &s->fmt)
                                        : CMVideoFormatDescriptionCreateFromHEVCParameterSets(NULL, 3, ps, pl, 4, NULL, &s->fmt);
    }
    if (e) { os_log_error(lg(), "format description: %d", (int)e); return ERR_MALFUNCTION; }
    s->dirty = 0;
    os_log(lg(), "%c%c%c%c %dx%d %d-bit, %.2f fps, %s %lld bit/s (cap %lld), QP %d, key every %u", (char)(s->cc >> 24), (char)(s->cc >> 16), (char)(s->cc >> 8),
           (char)s->cc, s->w, s->h, c.bit_depth, fps, c.rate_control == 1 ? "CBR" : c.rate_control == 2 ? "VBR" : "constant QP", (long long)c.bitrate,
           (long long)c.max_bitrate, c.qp, c.idr_period);
    return NVG_VT_OK_ENC;
}

/* the packet as a sample, into s->sample (the packet itself lives only until the next encode) */
static size_t to_sample(NVGEncoder *s, const nvg_packet *pk)
{
    if (s->sample_cap < pk->size + 64) {
        free(s->sample); s->sample_cap = pk->size * 2 + 64; s->sample = malloc(s->sample_cap);
        if (!s->sample) { s->sample_cap = 0; return 0; }
    }
    return nvg_vtenc_sample(s->codec, pk->data, pk->size, s->sample, s->sample_cap);
}

static OSStatus emit(NVGEncoder *s, NVGEncFrameRef frame, size_t n, int key, CMTime pts, CMTime duration)
{
    CMBlockBufferRef bb = NULL; CMSampleBufferRef sb = NULL;
    OSStatus e = CMBlockBufferCreateWithMemoryBlock(NULL, NULL, n, NULL, NULL, 0, n, kCMBlockBufferAssureMemoryNowFlag, &bb);
    if (!e) e = CMBlockBufferReplaceDataBytes(s->sample, bb, 0, n);
    CMSampleTimingInfo ti = { duration, pts, pts };         /* no reordering: decode time = presentation time */
    if (!e) e = CMSampleBufferCreateReady(NULL, bb, s->fmt, 1, 1, &ti, 1, &n, &sb);
    if (bb) CFRelease(bb);
    if (!e) {
        /* V3: a key frame says so (NotSync false), as remote-desktop clients look for it; the others depend on earlier ones */
        CFArrayRef att = CMSampleBufferGetSampleAttachmentsArray(sb, true);
        CFMutableDictionaryRef a = att && CFArrayGetCount(att) ? (CFMutableDictionaryRef)CFArrayGetValueAtIndex(att, 0) : NULL;
        if (a) {
            CFDictionarySetValue(a, kCMSampleAttachmentKey_NotSync, key ? kCFBooleanFalse : kCFBooleanTrue);
            CFDictionarySetValue(a, kCMSampleAttachmentKey_DependsOnOthers, key ? kCFBooleanFalse : kCFBooleanTrue);
        }
    }
    VTEncoderSessionEmitEncodedFrame(s->session, frame, e, 0, e ? NULL : sb);
    if (sb) CFRelease(sb);
    return e;
}

static OSStatus encode_frame(NVGObjectRef enc, NVGEncFrameRef frame, CVImageBufferRef ib, CMTime pts, CMTime duration, CFDictionaryRef props, VTEncodeInfoFlags *info)
{
    NVGEncoder *s = est(enc);
    if (info) *info = 0;
    if (!ib || CFGetTypeID(ib) != CVPixelBufferGetTypeID()) { VTEncoderSessionEmitEncodedFrame(s->session, frame, ERR_PARAM, 0, NULL); return ERR_PARAM; }
    int force = props && bool_of(CFDictionaryGetValue(props, kVTEncodeFrameOptionKey_ForceKeyFrame));
    /* a property set since the encoder was made takes effect at a key frame of a new encoder */
    if (s->enc && s->dirty) { drop_encoder(s); force = 1; }
    if (!s->enc) {
        OSStatus e = open_encoder(s, duration);
        if (e) { VTEncoderSessionEmitEncodedFrame(s->session, frame, e, 0, NULL); return e; }
    }
    CVPixelBufferRef pb = ib;
    const OSType pf = CVPixelBufferGetPixelFormatType(pb);
    const int ten = pf == kCVPixelFormatType_420YpCbCr10BiPlanarVideoRange || pf == kCVPixelFormatType_420YpCbCr10BiPlanarFullRange;
    const int eight = pf == kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange || pf == kCVPixelFormatType_420YpCbCr8BiPlanarFullRange;
    if ((s->ten ? !ten : !eight) || (int32_t)CVPixelBufferGetWidth(pb) != s->w || (int32_t)CVPixelBufferGetHeight(pb) != s->h) {
        os_log_error(lg(), "source '%c%c%c%c' %zux%zu, not what the session asked for", (char)(pf >> 24), (char)(pf >> 16), (char)(pf >> 8), (char)pf,
                     CVPixelBufferGetWidth(pb), CVPixelBufferGetHeight(pb));
        VTEncoderSessionEmitEncodedFrame(s->session, frame, ERR_PIXEL, 0, NULL);
        return ERR_PIXEL;
    }
    if (CVPixelBufferLockBaseAddress(pb, kCVPixelBufferLock_ReadOnly)) { VTEncoderSessionEmitEncodedFrame(s->session, frame, ERR_MALFUNCTION, 0, NULL); return ERR_MALFUNCTION; }
    const uint8_t *plane[2] = { CVPixelBufferGetBaseAddressOfPlane(pb, 0), CVPixelBufferGetBaseAddressOfPlane(pb, 1) };
    const size_t stride[2] = { CVPixelBufferGetBytesPerRowOfPlane(pb, 0), CVPixelBufferGetBytesPerRowOfPlane(pb, 1) };
    nvg_packet pk; char why[256] = "";
    pthread_mutex_lock(&g_encode);
    int rc = nvg_venc_encode(s->enc, plane, stride, force, s->frames, &pk, why, sizeof why);
    size_t n = rc ? 0 : to_sample(s, &pk);
    const int key = !rc && pk.key;
    pthread_mutex_unlock(&g_encode);
    CVPixelBufferUnlockBaseAddress(pb, kCVPixelBufferLock_ReadOnly);
    OSStatus e;
    if (rc || !n) {
        os_log_error(lg(), "encode %llu (%d): %{public}s", (unsigned long long)s->frames, rc, rc ? why : "malformed packet");
        e = ERR_MALFUNCTION;
        VTEncoderSessionEmitEncodedFrame(s->session, frame, e, 0, NULL);
    } else e = emit(s, frame, n, key, pts, duration);   /* outside the lock: the client's callback runs in it */
    s->frames++;
    return e;
}

static OSStatus complete_frames(NVGObjectRef e, CMTime until) { (void)e; (void)until; return NVG_VT_OK_ENC; }   /* nothing is held back */

static const NVGEncBaseClass g_base = { 1, sizeof(NVGEncoder), NULL, NULL, finalize, copy_debug_description, copy_property, set_property, NULL, NULL };
static const NVGEncoderClass g_encoder = { 1, start_session, encode_frame, complete_frames, copy_supported_property_dictionary, { NULL } };
static const NVGEncVTable g_vtable = { NULL, &g_base, &g_encoder };

__attribute__((visibility("default")))
OSStatus NVGVideoEncoder_CreateInstance(FourCharCode codec, CFAllocatorRef alloc, NVGObjectRef *out)
{
    const int c = codec == kCMVideoCodecType_H264 ? NVG_VCODEC_H264 : codec == kCMVideoCodecType_HEVC ? NVG_VCODEC_H265 : codec == 'av01' ? NVG_VCODEC_AV1 : 0;
    if (!c) return ERR_NOT_FOUND;
    NVGObjectRef o = NULL;
    OSStatus e = CMDerivedObjectCreate(alloc, &g_vtable, VTVideoEncoderGetClassID(), &o);
    if (e) return e;
    NVGEncoder *s = CMBaseObjectGetDerivedStorage(o);
    memset(s, 0, sizeof *s);
    s->codec = c; s->cc = codec; s->quality = -1;
    *out = o;
    return NVG_VT_OK_ENC;
}

/* What the GPU encodes (measured by nvg_venc_probe), registered at VTRating 1000 like the reference's NVENC encoders; the
 * selection properties list ProfileLevel (what nvg_venc writes) and EnableLowLatencyRateControl, as VideoToolbox drops an
 * encoder from the candidates when a specification names a key it does not declare. NVGVIDEO_ENCODE=0 leaves them out. */
__attribute__((visibility("default")))
OSStatus NVGVideoEncoder_Register(void)
{
    static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
    static int done;
    const char *off = getenv("NVGVIDEO_ENCODE");
    if (off && off[0] == '0') return NVG_VT_OK_ENC;
    pthread_mutex_lock(&m);
    if (done) { pthread_mutex_unlock(&m); return NVG_VT_OK_ENC; }
    done = 1;
    const char *why = "";
    nvg_video *v = NVGVideoPlugin_Video(&why);
    if (!v) { pthread_mutex_unlock(&m); os_log_error(lg(), "no GPU, no encoders: %{public}s", why); return ERR_NOT_FOUND; }
    const nvg_video_info *in = nvg_video_get_info(v);
    static const struct { FourCharCode cc; int idx; CFStringRef id, name; } c[] = {
        { 'avc1', 0, CFSTR("org.xnu-nvg.nvgvideo.encoder.avc1"), CFSTR("NVGVideo H.264 (Vulkan Video)") },
        { 'hvc1', 1, CFSTR("org.xnu-nvg.nvgvideo.encoder.hvc1"), CFSTR("NVGVideo HEVC (Vulkan Video)") },
        { 'av01', 2, CFSTR("org.xnu-nvg.nvgvideo.encoder.av01"), CFSTR("NVGVideo AV1 (Vulkan Video)") } };
    int32_t r = 1000; CFNumberRef rating = CFNumberCreate(NULL, kCFNumberSInt32Type, &r);
    const void *llv[] = { kCFBooleanTrue, kCFBooleanFalse };
    CFArrayRef llrc = CFArrayCreate(NULL, llv, 2, &kCFTypeArrayCallBacks);
    OSStatus worst = NVG_VT_OK_ENC;
    for (size_t i = 0; i < sizeof c / sizeof *c; i++) {
        const nvg_video_enc_info *ci = &in->enc[c[i].idx];
        if (!ci->implemented || !ci->in_queue || !ci->probed) { os_log(lg(), "%{public}@: the GPU does not encode it here", c[i].name); continue; }
        CFMutableArrayRef profiles = CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks);
        if (c[i].idx == 0) { CFArrayAppendValue(profiles, kVTProfileLevel_H264_High_AutoLevel); CFArrayAppendValue(profiles, kVTProfileLevel_H264_Main_AutoLevel); }
        if (c[i].idx == 1) { CFArrayAppendValue(profiles, kVTProfileLevel_HEVC_Main_AutoLevel); if (ci->formats & 2) CFArrayAppendValue(profiles, kVTProfileLevel_HEVC_Main10_AutoLevel); }
        const void *sk[] = { kVTVideoEncoderSpecification_EnableLowLatencyRateControl, kVTCompressionPropertyKey_ProfileLevel }, *sv[] = { llrc, profiles };
        CFDictionaryRef sel = CFDictionaryCreate(NULL, sk, sv, c[i].idx == 2 ? 1 : 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        const void *k[] = { CFSTR("CMClassImplementationID"), CFSTR("CMClassImplementationName"), CFSTR("VTIsHardwareAccelerated"), CFSTR("VTRating"),
                            kVTVideoEncoderList_SupportedSelectionProperties };
        const void *vv[] = { c[i].id, c[i].name, kCFBooleanTrue, rating, sel };
        CFDictionaryRef info = CFDictionaryCreate(NULL, k, vv, 5, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        OSStatus e = VTRegisterVideoEncoderWithInfo(c[i].cc, info, (void *)NVGVideoEncoder_CreateInstance);
        os_log(lg(), "%{public}@ encoder registered: %d", c[i].name, (int)e);
        if (e && !worst) worst = e;
        CFRelease(info); CFRelease(sel); CFRelease(profiles);
    }
    CFRelease(llrc); CFRelease(rating);
    pthread_mutex_unlock(&m);
    return worst;
}
