/* NVGVideo's VideoToolbox-shaped layer: what the decoder plugin needs, with no Apple types, so it is tested on the host.
 * A VideoToolbox sample (one access unit, length-prefixed, with avcC/hvcC from the format description) goes in; each
 * decoded frame is written into a destination the plugin provides (the locked planes of a CVPixelBuffer/IOSurface) and
 * delivered in display order. Status codes are VideoToolbox's (VTErrors.h). GPL-3.0-only. */
#ifndef NVG_VT_H
#define NVG_VT_H
#include "nvg_video.h"

#define NVG_FOURCC(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))
/* CMVideoCodecType */
#define NVG_VT_CODEC_AVC1 NVG_FOURCC('a', 'v', 'c', '1')
#define NVG_VT_CODEC_HVC1 NVG_FOURCC('h', 'v', 'c', '1')
#define NVG_VT_CODEC_HEV1 NVG_FOURCC('h', 'e', 'v', '1')
#define NVG_VT_CODEC_AV01 NVG_FOURCC('a', 'v', '0', '1')   /* extradata: av1C (4 bytes, then the sequence header OBU) */
#define NVG_VT_CODEC_VP09 NVG_FOURCC('v', 'p', '0', '9')   /* no extradata: each sample is a frame or superframe */
/* CVPixelFormatType of the frames handed out: 8-bit and 10-bit 4:2:0 bi-planar, video range */
#define NVG_VT_PIX_420V NVG_FOURCC('4', '2', '0', 'v')
#define NVG_VT_PIX_X420 NVG_FOURCC('x', '4', '2', '0')
/* OSStatus values of VTErrors.h (checked against the SDK on the Mac by the plugin's build) */
enum {
    NVG_VT_OK = 0,
    NVG_VT_ERR_ALLOCATION = -12904,        /* kVTAllocationFailedErr */
    NVG_VT_ERR_BAD_DATA = -12909,          /* kVTVideoDecoderBadDataErr */
    NVG_VT_ERR_UNSUPPORTED = -12910,       /* kVTVideoDecoderUnsupportedDataFormatErr */
    NVG_VT_ERR_MALFUNCTION = -12911        /* kVTVideoDecoderMalfunctionErr */
};

typedef struct nvg_vt_buf {
    uint8_t *plane[2];                     /* luma, interleaved chroma: locked and writable until deliver */
    size_t stride[2];                      /* bytes per row */
    void *handle;                          /* the plugin's own (the CVPixelBuffer) */
    uint64_t key;                          /* PA7: the memory the planes lie in (its IOSurface), 0 if none: see nvg_vt_ops.keep */
} nvg_vt_buf;

typedef struct nvg_vt_ops {
    void *ctx;
    /* A buffer of this pixel format and visible size to write the frame into. 0 = ok. */
    int (*acquire)(void *ctx, uint32_t pixel_format, uint32_t width, uint32_t height, nvg_vt_buf *buf);
    /* Frames come back in display order, tagged with the sample's user value. status != 0: the frame is lost, buf is untouched
     * (unlock it); handle is still the one acquire filled. */
    void (*deliver)(void *ctx, nvg_vt_buf *buf, uint64_t user, int status);
    /* PA7, optional: with keep.keep and keep.drop set, a buffer whose key is not 0 is written by the GPU straight into its pages
     * (nvg_vdec_read_host), which stay imported while keep holds the key; else, or when its pages cannot be imported, the
     * frame is copied through a staging buffer by the CPU as before. */
    nvg_host_keep keep;
} nvg_vt_ops;

typedef struct nvg_vt nvg_vt;

/* Creates a session for a CMVideoCodecType and its avcC/hvcC (NULL for Annex B samples). status: NVG_VT_*; why says it in words. */
int nvg_vt_create(nvg_video *v, uint32_t codec, const uint8_t *extradata, size_t n, const nvg_vt_ops *ops, nvg_vt **out, char *why, size_t why_len);
/* One sample (one picture). Frames ready for output are delivered before this returns, each with its own status. The return
 * value is about this sample only: != 0 means it never reached the decoder (the caller reports that frame itself). */
int nvg_vt_decode(nvg_vt *s, const uint8_t *sample, size_t n, uint64_t user, char *why, size_t why_len);
/* VTDecompressionSessionFinishDelayedFrames / seek / end: delivers every frame still held back. */
int nvg_vt_finish(nvg_vt *s, char *why, size_t why_len);
void nvg_vt_destroy(nvg_vt *s);
/* PA7 (NVGVIDEO_HOST): frames written straight into the buffer's pages, and kept imports found on moved pages */
void nvg_vt_host_stats(const nvg_vt *s, uint64_t *frames, uint64_t *moved);
/* The pixel formats the hardware decodes for this codec (VTDecoder's supported pixel format list): 0-terminated copy into out (up to cap). */
size_t nvg_vt_pixel_formats(const nvg_video *v, uint32_t codec, uint32_t *out, size_t cap);

#endif
