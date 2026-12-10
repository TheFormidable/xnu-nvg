/* NVGVideo: frame-codec slot bookkeeping. See nvg_fdpb.h. Apache-2.0. */
#include <string.h>
#include "nvg_fdpb.h"

static int slot_used(const nvg_fdpb *f, int s) { return f->refs[s] > 0 || f->held[s] > 0 || f->busy[s]; }

void nvg_fdpb_init(nvg_fdpb *f, int nslots)
{
    memset(f, 0, sizeof *f);
    f->nslots = nslots > NVG_FDPB_SLOTS ? NVG_FDPB_SLOTS : nslots;
    for (int i = 0; i < NVG_FDPB_REFS; i++) f->map[i] = -1;
}

int nvg_fdpb_alloc(nvg_fdpb *f)
{
    for (int s = 0; s < f->nslots; s++)
        if (!slot_used(f, s)) { f->busy[s] = 1; return s; }
    return -1;
}

void nvg_fdpb_done(nvg_fdpb *f, int slot) { if (slot >= 0 && slot < f->nslots) f->busy[slot] = 0; }

void nvg_fdpb_map(nvg_fdpb *f, int name, int slot)
{
    if (name < 0 || name >= NVG_FDPB_REFS) return;
    if (f->map[name] >= 0 && f->refs[f->map[name]] > 0) f->refs[f->map[name]]--;
    f->map[name] = slot;
    if (slot >= 0 && slot < f->nslots) f->refs[slot]++; else f->map[name] = -1;
}

void nvg_fdpb_refresh(nvg_fdpb *f, unsigned flags, int slot)
{
    for (int i = 0; i < NVG_FDPB_REFS; i++) if (flags & (1u << i)) nvg_fdpb_map(f, i, slot);
}

int nvg_fdpb_hold(nvg_fdpb *f, int slot, int delta)
{
    if (slot < 0 || slot >= f->nslots) return -1;
    f->held[slot] += delta;
    if (f->held[slot] < 0) { f->held[slot] = 0; return -1; }
    return 0;
}

int nvg_fdpb_in_use(const nvg_fdpb *f)
{
    for (int s = 0; s < f->nslots; s++) if (slot_used(f, s)) return 1;
    return 0;
}
