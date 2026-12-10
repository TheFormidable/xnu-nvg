/* NVGVideo: hardware video decode over the proprietary driver's Vulkan Video (VK_KHR_video_decode_h264/h265), the engine
 * behind the VideoToolbox decoder plugin (docs/06-video-audio.md, option V1). One nvg_video per process (an instance, the
 * device with the decode queue); one nvg_vdec per decoder session. Samples go in as VideoToolbox gives them (length-prefixed
 * with avcC/hvcC extradata, or Annex B); frames come out in display order; pixels are read back as NV12/P010 planes.
 * Apache-2.0. */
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
    NVG_VIDEO_E_RECONFIG = -7      /* the stream's format changed: flush, read and release every frame, then decode the same sample again */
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

typedef struct nvg_video_info {
    uint32_t decode_family, encode_family;     /* UINT32_MAX when absent */
    uint32_t decode_ops, encode_ops;           /* VkVideoCodecOperationFlagsKHR as the queue family lists them */
    nvg_video_codec_info dec[4];               /* H.264, HEVC, AV1, VP9 */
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

int nvg_vdec_create(nvg_video *v, int codec, nvg_vdec **out, char *why, size_t why_len);
void nvg_vdec_destroy(nvg_vdec *d);
/* avcC / hvcC (ISO 14496-15): parameter sets and the NAL length size. Call before the first sample of a length-prefixed stream. */
int nvg_vdec_set_extradata(nvg_vdec *d, const uint8_t *x, size_t n, char *why, size_t why_len);
/* Decodes one sample: exactly one access unit (one picture). out receives up to NVG_DPB_MAX_OUT frames in display order (may be none: the DPB holds
 * them back). Each frame holds a slot until nvg_vdec_release. */
int nvg_vdec_decode(nvg_vdec *d, const uint8_t *sample, size_t n, int annexb, uint64_t user, nvg_frame *out, int *nout, char *why, size_t why_len);
/* End of stream or seek: every picture still held back, in display order. */
int nvg_vdec_flush(nvg_vdec *d, nvg_frame *out, int *nout, char *why, size_t why_len);
/* Copies the frame's visible area into dst[0] (luma) and dst[1] (interleaved chroma) with the given strides in bytes. */
int nvg_vdec_read(nvg_vdec *d, const nvg_frame *f, uint8_t *dst[2], const size_t stride[2], char *why, size_t why_len);
void nvg_vdec_release(nvg_vdec *d, const nvg_frame *f);

#endif
