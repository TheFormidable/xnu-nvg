/* NVGVideo: decoded picture buffer management for H.264 (frame pictures) and HEVC: picture order count, reference marking
 * (sliding window, MMCO; RPS), the slots of the Vulkan DPB image array and the output (bumping) order. Pure C11, no Vulkan:
 * the backend turns what this returns into VkVideoReferenceSlotInfoKHR and the Std reference infos. GPL-3.0-only.
 *
 * A slot is the layer of the DPB image array a picture lives in. It stays occupied while the picture is a reference, still
 * waits for output, or the backend holds it (nvg_dpb_hold: an output picture being copied out by the GPU). */
#ifndef NVG_DPB_H
#define NVG_DPB_H
#include <stdint.h>
#include "nvg_h264.h"
#include "nvg_hevc.h"

#define NVG_DPB_MAX_SLOTS 18       /* 16 reference frames + the current picture + one picture the backend still holds */
#define NVG_DPB_MAX_REFS 17
#define NVG_DPB_MAX_OUT 20

typedef struct nvg_ref {
    int slot;
    uint32_t frame_num;            /* H.264 */
    int32_t poc[2];                /* top, bottom (HEVC: poc[0] only) */
    int long_term, lt_idx, non_existing;
} nvg_ref;

typedef struct nvg_out {
    int slot;
    int32_t poc;
    uint64_t user;
} nvg_out;

typedef struct nvg_pic {
    int in_use, slot;
    int32_t poc[2];
    uint32_t frame_num; int32_t frame_num_wrap;   /* FrameNumWrap is negative once frame_num wrapped (8.2.4.1) */
    int is_ref, long_term, lt_idx, non_existing, needs_output, held, idr;
    uint64_t user;
} nvg_pic;

typedef struct nvg_dpb {
    nvg_pic pic[NVG_DPB_MAX_SLOTS];
    int nslots;                    /* usable slots: max_dpb_frames + 2 */
    int max_frames, num_reorder, max_latency_plus1;
    /* H.264 state */
    uint32_t max_frame_num; int max_lt_idx;
    int32_t prev_poc_msb, prev_poc_lsb; uint32_t prev_frame_num, prev_frame_num_offset, prev_ref_frame_num;
    int started;
    /* HEVC state */
    int32_t prev_tid0_poc; int no_rasl_output; int first_pic;
    int log2_max_poc_lsb;
} nvg_dpb;

typedef struct nvg_cur {
    int slot;
    int32_t poc[2];
    uint32_t frame_num;
    int is_ref, idr, skip;         /* skip: HEVC RASL picture that must not be decoded (its IRAP has NoRaslOutputFlag) */
    int nrefs; nvg_ref refs[NVG_DPB_MAX_REFS];
    /* HEVC: indexes into refs[] are not used; the RPS lists carry DPB slots (0xff = none) */
    uint8_t st_before[8], st_after[8], lt_curr[8];
    int missing_refs;
    uint64_t user;
} nvg_cur;

enum { NVG_DPB_OK = 0, NVG_DPB_FULL = -1, NVG_DPB_BAD = -2 };

void nvg_dpb_init(nvg_dpb *d, int max_frames, int num_reorder, int max_latency_plus1);
int nvg_dpb_hold(nvg_dpb *d, int slot, int delta);   /* +1 / -1 */

/* H.264: begin_picture fills cur (slot, POC, references) and returns pictures that must be output now (IDR flush);
 * end_picture applies the marking and returns pictures that became outputable. Both return NVG_DPB_* or the number of outputs >= 0 via *nout. */
int nvg_h264_dpb_begin(nvg_dpb *d, const nvg_h264_sps *sps, const nvg_h264_pps *pps, const nvg_h264_slice *sl, uint64_t user, nvg_cur *cur, nvg_out *out, int *nout);
/* The decoder orders the initial P list by FrameNum, not by PicNum (8.2.4.2.1): when the references straddle a frame_num wrap it
 * takes the old pictures first (K1, 10de:2d83, 620.70.06: the frame's MD5 is the one of that order). Explicit commands are
 * followed across a wrap, so such a slice is rewritten with its whole list 0 spelled out. nal: the slice NAL sl was parsed from.
 * Returns 0 when the slice can be sent as it is, 1 with *out (malloc'ed) and *outn, -1 on error. */
int nvg_h264_fix_list0(const nvg_h264_sps *sps, int cabac, const nvg_h264_slice *sl, const nvg_cur *cur, const uint8_t *nal, size_t n,
                       uint8_t **out, size_t *outn);
int nvg_h264_dpb_end(nvg_dpb *d, const nvg_h264_sps *sps, const nvg_h264_slice *sl, const nvg_cur *cur, nvg_out *out, int *nout);

/* HEVC: begin derives POC and the RPS (marking pictures not in it as unused), allocates the slot, bumps outputs; end stores the output state. */
int nvg_hevc_dpb_begin(nvg_dpb *d, const nvg_hevc_sps *sps, const nvg_hevc_slice *sl, uint64_t user, nvg_cur *cur, nvg_out *out, int *nout);
int nvg_hevc_dpb_end(nvg_dpb *d, const nvg_hevc_sps *sps, const nvg_hevc_slice *sl, const nvg_cur *cur, nvg_out *out, int *nout);

/* End of stream / seek: output everything left in POC order and empty the DPB. */
int nvg_dpb_flush(nvg_dpb *d, nvg_out *out, int *nout);
/* Output everything waiting, in POC order, and keep the reference pictures: the stream goes on (VideoToolbox's
 * FinishDelayedFrames, which a player calls after its preroll picture and then sends the P pictures that follow). */
int nvg_dpb_drain(nvg_dpb *d, nvg_out *out, int *nout);

#endif
