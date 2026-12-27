/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef NVG_SURFACE_RULES_H
#define NVG_SURFACE_RULES_H

#include <stdint.h>

/* Geometry copied from the public IOSurface description used by the NVGA grant ABI. */
struct nvg_surface_geometry {
    uint64_t allocation_size;
    uint64_t offset[2];
    uint32_t row_bytes[2], width[2], height[2], bytes_per_element[2];
    uint32_t element_width[2], element_height[2];
    uint32_t plane_count;
    /* V9: the process has no CPU mapping of the surface (a protected IOSurface, DRM video), so the planes' offsets are
     * not known here: their range and overlap are left to NVGA's grant, which checks each plane against the surface's
     * own memory descriptor (nvga_surf.cpp plane_geometry). Everything else is still checked. */
    uint32_t offsets_unknown;
};

enum nvg_surface_rule_error {
    NVG_SURFACE_RULE_OK = 0,
    NVG_SURFACE_RULE_PLANES,
    NVG_SURFACE_RULE_INDEX,
    NVG_SURFACE_RULE_EMPTY,
    NVG_SURFACE_RULE_BLOCK,
    NVG_SURFACE_RULE_ROW,
    NVG_SURFACE_RULE_PITCH,
    NVG_SURFACE_RULE_RANGE,
    NVG_SURFACE_RULE_OVERLAP,
    NVG_SURFACE_RULE_FORMAT,
    NVG_SURFACE_RULE_SIZE
};

static inline uint64_t nvg_surface_plane_bytes(const struct nvg_surface_geometry *g, uint32_t i)
{
    return (uint64_t)g->row_bytes[i] * g->height[i];
}

static inline int nvg_surface_plane_valid(const struct nvg_surface_geometry *g, uint32_t i)
{
    if (!g->width[i] || !g->height[i] || !g->row_bytes[i] || !g->bytes_per_element[i])
        return NVG_SURFACE_RULE_EMPTY;
    if (g->element_width[i] != 1 || g->element_height[i] != 1) return NVG_SURFACE_RULE_BLOCK;
    if ((uint64_t)g->width[i] * g->bytes_per_element[i] > g->row_bytes[i]) return NVG_SURFACE_RULE_ROW;
    if (g->row_bytes[i] % 32u) return NVG_SURFACE_RULE_PITCH;
    const uint64_t bytes = nvg_surface_plane_bytes(g, i);
    if (bytes > UINT32_MAX || (g->allocation_size && bytes > g->allocation_size)) return NVG_SURFACE_RULE_RANGE;
    if (!g->offsets_unknown && (g->offset[i] > UINT32_MAX || g->offset[i] > g->allocation_size ||
                                bytes > g->allocation_size - g->offset[i])) return NVG_SURFACE_RULE_RANGE;
    return NVG_SURFACE_RULE_OK;
}

static inline int nvg_surface_texture_rule(const struct nvg_surface_geometry *g, uint32_t plane,
                                           uint32_t width, uint32_t height, uint32_t bytes_per_pixel)
{
    if (!g || (g->plane_count != 1 && g->plane_count != 2)) return NVG_SURFACE_RULE_PLANES;
    if (plane >= g->plane_count) return NVG_SURFACE_RULE_INDEX;
    for (uint32_t i = 0; i < g->plane_count; i++) {
        int e = nvg_surface_plane_valid(g, i);
        if (e) return e;
    }
    if (g->plane_count == 2 && !g->offsets_unknown) {
        uint64_t a0 = g->offset[0], e0 = a0 + nvg_surface_plane_bytes(g, 0);
        uint64_t a1 = g->offset[1], e1 = a1 + nvg_surface_plane_bytes(g, 1);
        if (a0 < e1 && a1 < e0) return NVG_SURFACE_RULE_OVERLAP;
    }
    if (bytes_per_pixel != g->bytes_per_element[plane]) {
        /* Metal lets a texture view a plane in another format of the same row bytes (Unity's video decode reads an
         * 8-bit luma plane 1920 wide as RGBA8 480 wide, K1 14-dic): the same bytes a row and the same height */
        if ((uint64_t)width * bytes_per_pixel != (uint64_t)g->width[plane] * g->bytes_per_element[plane] ||
            g->row_bytes[plane] % bytes_per_pixel) return NVG_SURFACE_RULE_FORMAT;
        if (height != g->height[plane]) return NVG_SURFACE_RULE_SIZE;
        return NVG_SURFACE_RULE_OK;
    }
    if (width != g->width[plane] || height != g->height[plane]) return NVG_SURFACE_RULE_SIZE;
    return NVG_SURFACE_RULE_OK;
}

static inline const char *nvg_surface_rule_name(int e)
{
    switch (e) {
    case NVG_SURFACE_RULE_OK: return "eligible";
    case NVG_SURFACE_RULE_PLANES: return "unsupported plane count";
    case NVG_SURFACE_RULE_INDEX: return "plane index out of range";
    case NVG_SURFACE_RULE_EMPTY: return "empty plane geometry";
    case NVG_SURFACE_RULE_BLOCK: return "block elements unsupported";
    case NVG_SURFACE_RULE_ROW: return "row shorter than plane width";
    case NVG_SURFACE_RULE_PITCH: return "row pitch is not 32-byte aligned";
    case NVG_SURFACE_RULE_RANGE: return "plane range exceeds grant or allocation bounds";
    case NVG_SURFACE_RULE_OVERLAP: return "plane ranges overlap";
    case NVG_SURFACE_RULE_FORMAT: return "texture pixel size differs from plane element size";
    case NVG_SURFACE_RULE_SIZE: return "texture size differs from plane geometry";
    default: return "unknown surface rule";
    }
}

#endif
