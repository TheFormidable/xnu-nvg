/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef NVG_PRESENT_RECORDS_H
#define NVG_PRESENT_RECORDS_H
#include <stdint.h>

#define NVG_PRESENT_RECORD_LIMIT 16u
struct nvg_present_record {
    uint32_t count, overflow;
    uint32_t surface[NVG_PRESENT_RECORD_LIMIT];
    uint32_t plane_mask[NVG_PRESENT_RECORD_LIMIT];
};

static inline void nvg_present_record_reset(struct nvg_present_record *r)
{
    r->count = 0;
    r->overflow = 0;
}

static inline void nvg_present_record_note(struct nvg_present_record *r, uint32_t surface, uint32_t plane)
{
    if (!surface) return;
    for (uint32_t i = 0; i < r->count && i < NVG_PRESENT_RECORD_LIMIT; i++) {
        if (r->surface[i] == surface) {
            r->plane_mask[i] |= 1u << (plane & 31u);
            return;
        }
    }
    if (r->count == NVG_PRESENT_RECORD_LIMIT) {
        r->overflow = 1;
        return;
    }
    r->surface[r->count] = surface;
    r->plane_mask[r->count] = 1u << (plane & 31u);
    r->count++;
}
#endif
