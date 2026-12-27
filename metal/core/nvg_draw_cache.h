/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef NVG_DRAW_CACHE_H
#define NVG_DRAW_CACHE_H
#include <stdint.h>

#define NVG_DRAW_VERTEX_BINDINGS 31u
struct nvg_draw_cache {
    uint32_t topology_plus_one, restart_plus_one, index_type_plus_one;
    uint64_t index_buffer, index_offset;
    uint64_t vertex_buffer[NVG_DRAW_VERTEX_BINDINGS], vertex_offset[NVG_DRAW_VERTEX_BINDINGS];
};

static inline void nvg_draw_cache_reset(struct nvg_draw_cache *c) { *c = (struct nvg_draw_cache){ 0 }; }
static inline int nvg_draw_cache_topology(struct nvg_draw_cache *c, uint32_t topology, uint32_t restart, int *emit_restart)
{
    int emit_topology = c->topology_plus_one != topology + 1u;
    *emit_restart = c->restart_plus_one != restart + 1u;
    c->topology_plus_one = topology + 1u;
    c->restart_plus_one = restart + 1u;
    return emit_topology;
}
static inline int nvg_draw_cache_index(struct nvg_draw_cache *c, uint64_t buffer, uint64_t offset, uint32_t type)
{
    int emit = !buffer || c->index_buffer != buffer || c->index_offset != offset || c->index_type_plus_one != type + 1u;
    c->index_buffer = buffer; c->index_offset = offset; c->index_type_plus_one = type + 1u;
    return emit;
}
static inline int nvg_draw_cache_vertex(struct nvg_draw_cache *c, uint32_t binding, uint64_t buffer, uint64_t offset, int dynamic_stride)
{
    if (binding >= NVG_DRAW_VERTEX_BINDINGS) return 1;
    int emit = dynamic_stride || !buffer || c->vertex_buffer[binding] != buffer || c->vertex_offset[binding] != offset;
    c->vertex_buffer[binding] = buffer; c->vertex_offset[binding] = offset;
    return emit;
}
#endif
