/* The encoder session (struct nvg_venc) and what nvg_venc*.c share. GPL-3.0-only. */
#ifndef NVG_VENC_PRIV_H
#define NVG_VENC_PRIV_H
#include "nvg_video_priv.h"
#include <stdlib.h>
#include <string.h>

#define NSLOT_MAX 9 /* up to 8 references and the picture being coded */
#define NO_REF 0xFF
#define GOP_MAX 30000u /* POC and frame_num stay inside 16 bits */

/* ------------------------------------------------------------------ profiles and capabilities */

typedef struct eprof {
    VkVideoProfileInfoKHR p;
    VkVideoEncodeUsageInfoKHR usage;
    union {
        VkVideoEncodeH264ProfileInfoKHR h264;
        VkVideoEncodeH265ProfileInfoKHR h265;
        VkVideoEncodeAV1ProfileInfoKHR av1;
    } c;
    VkVideoProfileListInfoKHR list;
} eprof;

typedef struct ecaps {
    VkVideoCapabilitiesKHR c;
    VkVideoEncodeCapabilitiesKHR ec;
    union {
        VkVideoEncodeH264CapabilitiesKHR h264;
        VkVideoEncodeH265CapabilitiesKHR h265;
        VkVideoEncodeAV1CapabilitiesKHR av1;
    } x;
} ecaps;

/* ------------------------------------------------------------------ buffers */

typedef struct ebuf {
    VkBuffer b;
    VkDeviceMemory m;
    void *p;
    size_t size;
    int coherent;
} ebuf;

/* ------------------------------------------------------------------ encoder */

typedef struct eslot {
    int used;
    int32_t poc;        /* H.264/HEVC POC, AV1 order hint (full counter) */
    uint32_t frame_num; /* H.264 */
    int type;           /* 0 IDR/key, 1 P */
} eslot;

struct nvg_venc {
    nvg_video *v;
    nvg_venc_config cfg;
    int ci;
    uint32_t cw, ch, nslots, nrefs_max;
    eprof prof;
    uint32_t off_align, size_align;
    uint32_t level; /* the Std level enum value of the codec */
    uint32_t sb64;  /* AV1: 1 when 64x64 superblocks */
    VkVideoSessionKHR session;
    VkDeviceMemory *sess_mem;
    uint32_t nsess_mem;
    VkVideoSessionParametersKHR params;
    VkImage dpb_img, src_img;
    VkDeviceMemory dpb_mem, src_mem;
    VkImageView dpb_view, src_view;
    VkFormat format;
    VkCommandPool pool;
    VkCommandBuffer cmd;
    VkFence fence;
    VkQueryPool qp;
    ebuf bs, stage;
    int need_reset;
    uint8_t *hdr;
    size_t hdr_n;
    uint8_t *out;
    size_t out_cap;
    /* GOP */
    uint32_t idr_period, since_idr, idr_pic_id;
    uint64_t frames;
    eslot slot[NSLOT_MAX];
    int refs[NSLOT_MAX];
    int nrefs;             /* active references, newest first */
    int ref_names;         /* AV1: how many reference names are used */
    uint32_t av1_names[7]; /* AV1: the reference names the driver allows for a single reference */
};

/* ------------------------------------------------------------------ one picture */

/* per-picture structures: everything the driver reads from the command stays alive until the submit returns */
typedef struct fctl {
    VkVideoReferenceSlotInfoKHR begin_slot[NSLOT_MAX + 1];
    VkVideoPictureResourceInfoKHR begin_res[NSLOT_MAX + 1];
    VkVideoReferenceSlotInfoKHR ref_slot[NSLOT_MAX];
    VkVideoPictureResourceInfoKHR ref_res[NSLOT_MAX];
    VkVideoReferenceSlotInfoKHR setup;
    VkVideoPictureResourceInfoKHR setup_res;
    VkVideoPictureResourceInfoKHR src_res;
    union {
        struct {
            StdVideoEncodeH264PictureInfo pic;
            StdVideoEncodeH264ReferenceListsInfo lists;
            StdVideoEncodeH264SliceHeader sh;
            VkVideoEncodeH264NaluSliceInfoKHR nalu;
            VkVideoEncodeH264PictureInfoKHR pi;
            StdVideoEncodeH264ReferenceInfo ref[NSLOT_MAX + 1];
            VkVideoEncodeH264DpbSlotInfoKHR dpb[NSLOT_MAX + 1];
        } h264;
        struct {
            StdVideoEncodeH265PictureInfo pic;
            StdVideoEncodeH265ReferenceListsInfo lists;
            StdVideoH265ShortTermRefPicSet rps;
            StdVideoEncodeH265SliceSegmentHeader sh;
            VkVideoEncodeH265NaluSliceSegmentInfoKHR nalu;
            VkVideoEncodeH265PictureInfoKHR pi;
            StdVideoEncodeH265ReferenceInfo ref[NSLOT_MAX + 1];
            VkVideoEncodeH265DpbSlotInfoKHR dpb[NSLOT_MAX + 1];
        } h265;
        struct {
            StdVideoEncodeAV1PictureInfo pic;
            StdVideoAV1TileInfo tile;
            uint16_t mi_col[2], mi_row[2], sbw[1], sbh[1];
            StdVideoAV1Quantization quant;
            StdVideoAV1Segmentation seg;
            StdVideoAV1LoopFilter lf;
            StdVideoAV1CDEF cdef;
            StdVideoAV1LoopRestoration lr;
            StdVideoAV1GlobalMotion gm;
            VkVideoEncodeAV1PictureInfoKHR pi;
            StdVideoEncodeAV1ReferenceInfo ref[NSLOT_MAX + 1];
            VkVideoEncodeAV1DpbSlotInfoKHR dpb[NSLOT_MAX + 1];
        } av1;
    } u;
    VkVideoEncodeInfoKHR ei;
} fctl;

const char *venc_ename(int codec);
VkResult venc_query_ecaps(nvg_video *v, int codec, eprof *ep, ecaps *c);
int venc_pick_level(nvg_venc *e, uint32_t max_idc, int has_max, char *why, size_t wl);
int venc_make_params(nvg_venc *e, char *why, size_t wl);
int venc_get_headers(nvg_venc *e, char *why, size_t wl);

#endif
