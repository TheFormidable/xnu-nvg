/* NVGVideo: slot bookkeeping for frame-based codecs (AV1, VP9): eight reference names that map onto DPB slots (several names may share one
 * slot), a slot held by the application while it reads the picture back, and the slot of the picture being decoded. Output order is decode
 * order for these codecs, so there is no reordering here. Pure C11, no Vulkan. Apache-2.0. */
#ifndef NVG_FDPB_H
#define NVG_FDPB_H
#include <stdint.h>

#define NVG_FDPB_SLOTS 12          /* 8 reference names + the current picture + 3 pictures the application may hold */
#define NVG_FDPB_REFS 8

typedef struct nvg_fdpb {
    int nslots;
    int map[NVG_FDPB_REFS];        /* reference name -> slot, -1 = empty */
    int refs[NVG_FDPB_SLOTS];      /* how many names point at the slot */
    int held[NVG_FDPB_SLOTS];      /* application holds */
    int busy[NVG_FDPB_SLOTS];      /* being decoded */
} nvg_fdpb;

void nvg_fdpb_init(nvg_fdpb *f, int nslots);
int nvg_fdpb_alloc(nvg_fdpb *f);                   /* a free slot (marked busy) or -1 */
void nvg_fdpb_done(nvg_fdpb *f, int slot);         /* the decode of the slot ended (or failed) */
void nvg_fdpb_map(nvg_fdpb *f, int name, int slot);/* name now refers to slot (-1 clears) */
void nvg_fdpb_refresh(nvg_fdpb *f, unsigned flags, int slot);   /* every name whose bit is set refers to slot */
int nvg_fdpb_hold(nvg_fdpb *f, int slot, int delta);
int nvg_fdpb_in_use(const nvg_fdpb *f);            /* any slot referenced, held or busy */
#endif
