/* NVGVideo: hardware video decode over the proprietary driver's Vulkan Video (VK_KHR_video_decode_h264/h265), the engine
 * behind the VideoToolbox decoder plugin (2508c38b:docs/historico/diseno/06-video-audio.md, option V1). One nvg_video per process (an instance, the
 * device with the decode queue); one nvg_vdec per decoder session. Samples go in as VideoToolbox gives them (length-prefixed
 * with avcC/hvcC extradata, or Annex B); frames come out in display order; pixels are read back as NV12/P010 planes.
 * GPL-3.0-only. */
#ifndef NVG_VIDEO_H
#define NVG_VIDEO_H
#include <stddef.h>
#include <stdint.h>
#include <vulkan/vulkan_core.h>

enum nvg_vcodec { NVG_VCODEC_H264 = 1, NVG_VCODEC_H265 = 2, NVG_VCODEC_AV1 = 4, NVG_VCODEC_VP9 = 8 };

enum {
    NVG_VIDEO_OK = 0,
    NVG_VIDEO_E_UNSUPPORTED = -2,  /* a valid stream the hardware or this build does not decode: the reason says why */
    NVG_VIDEO_E_BAD_STREAM = -3,
    NVG_VIDEO_E_DEVICE = -4,       /* Vulkan failed */
    NVG_VIDEO_E_NOMEM = -5,
    NVG_VIDEO_E_STATE = -6,        /* a missing parameter set, a full DPB */
    NVG_VIDEO_E_RECONFIG = -7,     /* the stream's format changed: flush, read and release every frame, then decode the same sample again */
    NVG_VIDEO_E_ARGUMENT = -8     /* invalid read arguments: NULL plane/stride or a destination stride shorter than a row */
};

/* What the driver says about one codec's decode, measured, never assumed. implemented says whether this build can drive it. */
typedef struct nvg_video_codec_info {
    int codec;
    int in_queue;                  /* the decode queue family lists the operation */
    int implemented;               /* nvg_vdec_* decodes it */
    int probed;                    /* a profile answered vkGetPhysicalDeviceVideoCapabilitiesKHR */
    uint32_t max_width, max_height;
    uint32_t max_dpb_slots, max_active_refs;
    uint32_t bitstream_offset_align, bitstream_size_align;
    int dpb_output_coincide, dpb_output_distinct;
    uint32_t formats;              /* bit 0: 8-bit 4:2:0, bit 1: 10-bit 4:2:0, bit 2: 8-bit 4:2:2, bit 3: 10-bit 4:2:2, bit 4: 8-bit 4:4:4, bit 5: 10-bit 4:4:4 */
    uint32_t std_header_version;
} nvg_video_codec_info;

/* What the driver says about one codec's encode (H.264, HEVC, AV1), measured, never assumed. */
typedef struct nvg_video_enc_info {
    int codec;
    int in_queue;                  /* the encode queue family lists the operation */
    int implemented;               /* nvg_venc_* encodes it */
    int probed;                    /* a profile answered vkGetPhysicalDeviceVideoCapabilitiesKHR */
    uint32_t min_width, min_height, max_width, max_height;
    uint32_t max_dpb_slots, max_active_refs;
    uint32_t bitstream_offset_align, bitstream_size_align;
    uint32_t rate_control_modes;   /* VkVideoEncodeRateControlModeFlagsKHR (0 = driver default only) */
    uint32_t feedback_flags;       /* VkVideoEncodeFeedbackFlagsKHR the driver supports */
    uint32_t max_p_refs;           /* codec-specific limit of references of a predicted picture */
    int32_t min_qp, max_qp;        /* QP (H.264/HEVC) or q index (AV1) */
    uint32_t formats;              /* bit 0: 8-bit 4:2:0, bit 1: 10-bit 4:2:0 */
    uint32_t std_header_version;
} nvg_video_enc_info;

typedef struct nvg_video_info {
    uint32_t decode_family, encode_family;     /* UINT32_MAX when absent */
    uint32_t decode_ops, encode_ops;           /* VkVideoCodecOperationFlagsKHR as the queue family lists them */
    nvg_video_codec_info dec[4];               /* H.264, HEVC, AV1, VP9 */
    nvg_video_enc_info enc[3];                 /* H.264, HEVC, AV1 */
    char device_name[256];
    uint32_t vendor_id;
} nvg_video_info;

typedef struct nvg_video nvg_video;
typedef struct nvg_vdec nvg_vdec;

/* Creates the instance and the device from the driver's vkGetInstanceProcAddr (NGI's get_instance_proc_addr). */
int nvg_video_open(PFN_vkGetInstanceProcAddr gipa, const char *app, nvg_video **out, char *why, size_t why_len);
void nvg_video_close(nvg_video *v);
const nvg_video_info *nvg_video_get_info(const nvg_video *v);

typedef struct nvg_frame {
    uint64_t user;                 /* the tag given with the sample */
    int slot;
    uint32_t width, height;        /* visible size (after cropping) */
    int bit_depth;                 /* 8 or 10: NV12 or P010 (16-bit words, value in the high bits) */
    int chroma;                    /* 1 = 4:2:0, 2 = 4:2:2 */
    int32_t poc;
} nvg_frame;

/* Can this hardware and build decode the stream the extradata (avcC/hvcC) or the Annex B parameter sets describe? Fills why when not. */
int nvg_vdec_probe(nvg_video *v, int codec, const uint8_t *extradata, size_t n, int annexb, char *why, size_t why_len);
/* The same, and what the H.264/HEVC SPS says (zeros for AV1/VP9, or when there is no usable SPS). interlaced: H.264 that may
 * carry field pictures, which are only refused at the picture that has them. */
typedef struct { int bit_depth, chroma /* 1 4:2:0 or monochrome, 2 4:2:2, 3 4:4:4 */, monochrome, interlaced; } nvg_vdec_traits;
int nvg_vdec_probe_traits(nvg_video *v, int codec, const uint8_t *extradata, size_t n, int annexb, nvg_vdec_traits *t, char *why, size_t why_len);

int nvg_vdec_create(nvg_video *v, int codec, nvg_vdec **out, char *why, size_t why_len);
void nvg_vdec_destroy(nvg_vdec *d);
/* avcC / hvcC (ISO 14496-15): parameter sets and the NAL length size. Call before the first sample of a length-prefixed stream. */
int nvg_vdec_set_extradata(nvg_vdec *d, const uint8_t *x, size_t n, char *why, size_t why_len);
/* Opens the hardware session now from what set_extradata gave (H.264/HEVC SPS, AV1 sequence header); 0 when there is nothing to open
 * it from (VP9). Optional: the first picture opens it otherwise. */
int nvg_vdec_open_session(nvg_vdec *d, char *why, size_t why_len);
/* Decodes one sample: exactly one access unit (one picture). out receives up to NVG_DPB_MAX_OUT frames in display order (may be none: the DPB holds
 * them back). Each frame holds a slot until nvg_vdec_release. */
int nvg_vdec_decode(nvg_vdec *d, const uint8_t *sample, size_t n, int annexb, uint64_t user, nvg_frame *out, int *nout, char *why, size_t why_len);
/* End of stream or seek: every picture still held back, in display order. */
int nvg_vdec_flush(nvg_vdec *d, nvg_frame *out, int *nout, char *why, size_t why_len);
/* The same pictures out, but the references kept: the stream goes on (nvg_vt_finish). */
int nvg_vdec_drain(nvg_vdec *d, nvg_frame *out, int *nout, char *why, size_t why_len);
/* Copies the frame's visible area into dst[0] (luma) and dst[1] (interleaved chroma). Strides are bytes per row and must
 * cover the visible row widths. Each destination plane must also be writable through its final visible row; the API does
 * not receive allocation capacities, so the caller owns that capacity contract. Invalid pointers or short strides are
 * rejected before any GPU work is submitted. */
int nvg_vdec_read(nvg_vdec *d, const nvg_frame *f, uint8_t *dst[2], const size_t stride[2], char *why, size_t why_len);
/* PA7: as nvg_vdec_read, but the GPU writes the frame straight into dst's own pages (imported as host memory,
 * VK_EXT_external_memory_host): no staging buffer and no CPU copy, as the reference driver lets the copy engine reach a
 * surface's pages. key (not 0) names the memory dst lies in, the CVPixelBuffer's IOSurface, which keep->keep(key) holds
 * (retains) for as long as the import of its pages is kept for the next frames; keep->drop(key) lets it go. key 0: the
 * import is made for this frame only. NVG_VIDEO_E_UNSUPPORTED: these pages cannot be imported (alignment, no extension,
 * odd crop); the caller then uses nvg_vdec_read. On by default; NVGVIDEO_HOST=0 turns it off. */
typedef struct nvg_host_keep { void *ctx; void (*keep)(void *ctx, uint64_t key); void (*drop)(void *ctx, uint64_t key); } nvg_host_keep;
int nvg_vdec_read_host(nvg_vdec *d, const nvg_frame *f, uint8_t *dst[2], const size_t stride[2], uint64_t key,
                       const nvg_host_keep *keep, char *why, size_t why_len);
void nvg_vdec_release(nvg_vdec *d, const nvg_frame *f);


/* ---- encode (nvg_venc.c): H.264, HEVC and AV1 over VK_KHR_video_encode_*. IPPP: an IDR/key frame every idr_period frames, every other
 * picture predicted from the last num_refs pictures; no B pictures, one slice/tile per picture. Constant QP, or CBR/VBR when the driver lists them. */
typedef struct nvg_venc nvg_venc;
typedef struct nvg_venc_config {
    int codec;                     /* NVG_VCODEC_H264, NVG_VCODEC_H265, NVG_VCODEC_AV1 */
    uint32_t width, height;        /* visible size; the coded size is rounded up to the codec's alignment and cropped back */
    int bit_depth;                 /* 8 (NV12) or 10 (P010) */
    uint32_t fps_num, fps_den;
    int rate_control;              /* 0 constant QP, 1 CBR, 2 VBR */
    int qp;                        /* constant QP (H.264/HEVC 0..51, AV1 q index 0..255); 0 = 26 or 128 */
    uint64_t bitrate, max_bitrate; /* bits per second for CBR/VBR */
    uint32_t idr_period;           /* frames between IDR/key frames; 0 = the encoder's maximum */
    int num_refs;                  /* references per predicted picture, 1..driver limit (0 = 1) */
    int h264_main;                 /* H.264 Main profile (no 8x8 transform) instead of High: what CoreMedia's screen recorder asks for */
} nvg_venc_config;
typedef struct nvg_packet {
    const uint8_t *data; size_t size;  /* valid until the next nvg_venc_encode/destroy; an access unit: H.264/HEVC Annex B (parameter sets before each IDR), AV1 low-overhead OBUs */
    int key;                           /* IDR / key frame */
    uint64_t user;
} nvg_packet;

int nvg_venc_create(nvg_video *v, const nvg_venc_config *cfg, nvg_venc **out, char *why, size_t why_len);
void nvg_venc_destroy(nvg_venc *e);
/* Parameter sets as the driver wrote them (H.264 SPS+PPS, HEVC VPS+SPS+PPS, AV1 sequence header OBU), for an avcC/hvcC/av1C builder. */
int nvg_venc_headers(nvg_venc *e, const uint8_t **data, size_t *size);
/* One picture in NV12/P010 planes (stride in bytes). force_key requests an IDR. */
int nvg_venc_encode(nvg_venc *e, const uint8_t *plane[2], const size_t stride[2], int force_key, uint64_t user, nvg_packet *out, char *why, size_t why_len);

#endif
