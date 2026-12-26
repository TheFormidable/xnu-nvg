/* SPDX-License-Identifier: GPL-3.0-only */
#include "nvg_draw_cache.h"
#include "nvg_present_records.h"
#include "nvg_surface_rules.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

int main(void)
{
    struct nvg_surface_geometry g = {
        .allocation_size = 1024, .plane_count = 2,
        .offset = { 0, 256 }, .row_bytes = { 32, 32 }, .width = { 32, 16 }, .height = { 4, 4 },
        .bytes_per_element = { 1, 2 }, .element_width = { 1, 1 }, .element_height = { 1, 1 }
    };
    assert(nvg_surface_texture_rule(&g, 0, 32, 4, 1) == NVG_SURFACE_RULE_OK);
    assert(nvg_surface_texture_rule(&g, 1, 16, 4, 2) == NVG_SURFACE_RULE_OK);
    assert(nvg_surface_texture_rule(&g, 1, 16, 4, 1) == NVG_SURFACE_RULE_FORMAT);
    assert(nvg_surface_texture_rule(&g, 0, 8, 4, 4) == NVG_SURFACE_RULE_OK);      /* RGBA8 view of 8-bit luma */
    assert(nvg_surface_texture_rule(&g, 0, 8, 3, 4) == NVG_SURFACE_RULE_SIZE);
    assert(nvg_surface_texture_rule(&g, 1, 32, 4, 1) == NVG_SURFACE_RULE_OK);      /* R8 view of the RG8 chroma plane */
    assert(nvg_surface_texture_rule(&g, 0, 9, 4, 4) == NVG_SURFACE_RULE_FORMAT);   /* not exactly the plane's row */
    g.offset[1] = 64;
    assert(nvg_surface_texture_rule(&g, 0, 32, 4, 1) == NVG_SURFACE_RULE_OVERLAP);
    g.offset[1] = 256; g.row_bytes[0] = 31;
    assert(nvg_surface_texture_rule(&g, 0, 32, 4, 1) == NVG_SURFACE_RULE_ROW);
    /* V9: a protected surface (no CPU mapping): offsets unknown, so range and overlap are NVGA's; the rest still holds */
    g.row_bytes[0] = 32; g.offset[0] = g.offset[1] = UINT64_MAX;
    assert(nvg_surface_texture_rule(&g, 0, 32, 4, 1) == NVG_SURFACE_RULE_RANGE);
    g.offsets_unknown = 1;
    assert(nvg_surface_texture_rule(&g, 0, 32, 4, 1) == NVG_SURFACE_RULE_OK);
    assert(nvg_surface_texture_rule(&g, 1, 16, 4, 2) == NVG_SURFACE_RULE_OK);
    assert(nvg_surface_texture_rule(&g, 1, 16, 4, 1) == NVG_SURFACE_RULE_FORMAT);
    g.height[1] = 40;   /* larger than the whole allocation: refused even with unknown offsets */
    assert(nvg_surface_texture_rule(&g, 1, 16, 40, 2) == NVG_SURFACE_RULE_RANGE);
    g.height[1] = 4; g.offsets_unknown = 0; g.offset[0] = 0; g.offset[1] = 256;

    struct nvg_present_record rec;
    nvg_present_record_reset(&rec);
    nvg_present_record_note(&rec, 7, 0);
    nvg_present_record_note(&rec, 7, 1);
    assert(rec.count == 1 && rec.surface[0] == 7 && rec.plane_mask[0] == 3);
    for (uint32_t i = 0; i < NVG_PRESENT_RECORD_LIMIT; i++) nvg_present_record_note(&rec, 100 + i, 0);
    assert(rec.count == NVG_PRESENT_RECORD_LIMIT && rec.overflow);

    struct nvg_draw_cache dc = { 0 };
    int restart = 0;
    assert(nvg_draw_cache_topology(&dc, 3, 1, &restart) && restart);
    assert(!nvg_draw_cache_topology(&dc, 3, 1, &restart) && !restart);
    assert(nvg_draw_cache_vertex(&dc, 2, 9, 64, 0));
    assert(!nvg_draw_cache_vertex(&dc, 2, 9, 64, 0));
    assert(nvg_draw_cache_index(&dc, 4, 0, 1));
    assert(!nvg_draw_cache_index(&dc, 4, 0, 1));
    puts("independent presentation/render helpers: PASS");
    return 0;
}
