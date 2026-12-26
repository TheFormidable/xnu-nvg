/* The decoder session (struct nvg_vdec) and what its files (nvg_vdec*.c) share. GPL-3.0-only. */
#ifndef NVG_VDEC_PRIV_H
#define NVG_VDEC_PRIV_H
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvg_video.h"
#include "nvg_video_priv.h"
#include "nvg_dpb.h"
#include "nvg_nal.h"
#include "nvg_av1.h"
#include "nvg_vp9.h"
#include "nvg_fdpb.h"

#define NVG_HAVE_AV1_STD 1      /* the Vulkan headers must carry the AV1 and VP9 Std headers (1.4.317 or newer) */
#define NVG_HAVE_VP9_STD 1

#define MAXSLICES 1024
#define NSLOTS_MAX NVG_DPB_MAX_SLOTS

/* ------------------------------------------------------------------ profiles */

typedef struct vprofile {
    VkVideoProfileInfoKHR p;
    VkVideoDecodeUsageInfoKHR usage;
    union {
        VkVideoDecodeH264ProfileInfoKHR h264;
        VkVideoDecodeH265ProfileInfoKHR h265;
#ifdef NVG_HAVE_AV1_STD
        VkVideoDecodeAV1ProfileInfoKHR av1;
#endif
#ifdef NVG_HAVE_VP9_STD
        VkVideoDecodeVP9ProfileInfoKHR vp9;
#endif
    } c;
    VkVideoProfileListInfoKHR list;
} vprofile;

typedef struct vcaps {
    VkVideoCapabilitiesKHR c;
    VkVideoDecodeCapabilitiesKHR dc;
    union { VkVideoDecodeH264CapabilitiesKHR h264; VkVideoDecodeH265CapabilitiesKHR h265;
#ifdef NVG_HAVE_AV1_STD
            VkVideoDecodeAV1CapabilitiesKHR av1;
#endif
#ifdef NVG_HAVE_VP9_STD
            VkVideoDecodeVP9CapabilitiesKHR vp9;
#endif
    } x;
} vcaps;

#define IPA(name) (v->vk.name = (PFN_vk##name)v->gipa(v->instance, "vk" #name));

/* ------------------------------------------------------------------ decoder session */

typedef struct buf { VkBuffer b; VkDeviceMemory m; void *p; size_t size; int coherent; } buf;

typedef struct rawps { uint8_t *d; size_t n; } rawps;

struct nvg_vdec {
    nvg_video *v;
    int codec;
    int nal_len_size;                    /* 0 = Annex B */
    /* parameter sets */
    nvg_h264_sps sps264[NVG_H264_MAX_SPS]; nvg_h264_pps pps264[NVG_H264_MAX_PPS];
    nvg_hevc_ps ps265;
    rawps raw_sps[NVG_H264_MAX_SPS > NVG_HEVC_MAX_SPS ? NVG_H264_MAX_SPS : NVG_HEVC_MAX_SPS];
    rawps raw_pps[NVG_H264_MAX_PPS];
    rawps raw_vps[NVG_HEVC_MAX_VPS];
    int params_dirty;
    /* active stream properties */
    int have_stream; uint32_t cw, ch, crop_x, crop_y, crop_w, crop_h; int depth, chroma, profile_std, profile_idc;
    int max_dpb_frames, num_reorder;
    int sps_gen;                         /* the SPS identity the session was built for */
    /* Vulkan objects */
    VkVideoSessionKHR session; VkDeviceMemory *sess_mem; uint32_t nsess_mem;
    VkVideoSessionParametersKHR params;
    VkImage dpb_img, out_img; VkDeviceMemory dpb_mem, out_mem; VkImageView dpb_view, out_view;
    VkFormat format; int distinct, coincide;   /* coincide: the DPB picture can be the output; both set: only pictures with film grain use out_img */
    uint8_t slot_out[NVG_FDPB_SLOTS];       /* the slot's output picture is in out_img */
    uint32_t nslots, img_w, img_h;
    VkCommandPool pool; VkCommandBuffer cmd; VkFence fence; VkQueryPool qp;
    buf bs, stage;
    uint32_t bs_off_align, bs_size_align;
    int need_reset;
    nvg_dpb dpb;
    vprofile prof;
    /* AV1 and VP9 (frame codecs): output is in decode order, references are eight names over a few DPB slots */
    int frame_codec, film_grain;
    int interlaced;                     /* H.264 with frame_mbs_only_flag 0: the interlaced profile */
    nvg_fdpb fdpb; nvg_av1_dec av1; nvg_vp9_state vp9; nvg_av1_tu *tu;
    int32_t out_count; uint32_t slot_w[NVG_FDPB_SLOTS], slot_h[NVG_FDPB_SLOTS];
    /* PA7: imports of the CVPixelBuffers' pages kept for the next frames (a pool cycles through a few buffers) */
    struct hostimp { uint64_t key, base, size, used; VkBuffer b; VkDeviceMemory m; nvg_host_keep keep; } host[8];
    uint64_t host_clock;
    struct hostimp host_tmp;             /* the import of a frame read without a key */
    uint64_t host_moved;                 /* PA7: kept imports found on pages the surface no longer uses */
};

/* ------------------------------------------------------------------ one picture */

typedef struct pic_in {
    const uint8_t *nal[MAXSLICES]; size_t size[MAXSLICES]; int n;
    uint64_t user;
    int intra;                          /* every slice I/SI */
} pic_in;

int vdec_fill_profile(vprofile *vp, int codec, int std_profile, int depth, int chroma, int film_grain);
VkResult vdec_query_caps(nvg_video *v, int codec, vprofile *vp, vcaps *c);
int vdec_codec_index(int codec);
int vdec_h264_std_profile(int profile_idc);
int vdec_h265_std_profile(int profile_idc);
void vdec_buf_destroy(nvg_vdec *d, buf *b);
int vdec_buf_create(nvg_vdec *d, buf *b, size_t size, VkBufferUsageFlags usage, int video_src, int cached, char *why, size_t wl);
void vdec_session_teardown(nvg_vdec *d);
const char *vdec_codec_name(int c);
int vdec_build_session(nvg_vdec *d, char *why, size_t wl);
int vdec_rebuild_params(nvg_vdec *d, char *why, size_t wl);
void vdec_img_barrier(const nvg_vdec *d, VkCommandBuffer cb, VkImage img, VkImageLayout from, VkImageLayout to, uint32_t layer, uint32_t nlayers,
                        VkPipelineStageFlags2 s0, VkAccessFlags2 a0, VkPipelineStageFlags2 s1, VkAccessFlags2 a1);
int vdec_submit_wait(nvg_vdec *d, VkCommandBuffer cb, char *why, size_t wl);
int vdec_ensure_bitstream(nvg_vdec *d, size_t need, char *why, size_t wl);
int vdec_submit_decode(nvg_vdec *d, const VkVideoDecodeInfoKHR *di, const VkVideoReferenceSlotInfoKHR *begin_slot, uint32_t nbegin, char *why, size_t wl);
int vdec_vk_depth_of(int bit_depth_minus8);
int vdec_ensure_session(nvg_vdec *d, uint32_t cw, uint32_t ch, int depth, int chroma, int std_profile, int max_dpb, int reorder, char *why, size_t wl);
void vdec_hold_out(nvg_vdec *d, const nvg_out *o, int n, nvg_frame *frames, int *nf, int max);
int vdec_finish_picture264(nvg_vdec *d, pic_in *pi, const nvg_h264_slice *first, nvg_frame *out, int *nout, char *why, size_t wl);
int vdec_finish_picture265(nvg_vdec *d, pic_in *pi, const nvg_hevc_slice *first, nvg_frame *out, int *nout, char *why, size_t wl);
int vdec_chroma_of(int subx, int suby);
int vdec_fc_ensure_session(nvg_vdec *d, uint32_t cw, uint32_t ch, int depth, int chroma, int std_profile, int film_grain, char *why, size_t wl);
int vdec_fc_sample_av1(nvg_vdec *d, const uint8_t *sample, size_t n, uint64_t user, nvg_frame *out, int *nout, char *why, size_t wl);
int vdec_fc_sample_vp9(nvg_vdec *d, const uint8_t *sample, size_t n, uint64_t user, nvg_frame *out, int *nout, char *why, size_t wl);
void vdec_host_drop(nvg_vdec *d, struct hostimp *h);

#endif
