// SPDX-License-Identifier: GPL-3.0-only
// NVGMetal's render probe (nvgmetal_render.m): a vertex function with a vertex descriptor ([[stage_in]]) and a matrix
// in a constant buffer, a fragment function with a tint in another. Compiled by Apple's Metal compiler on the CPU.
#include <metal_stdlib>
using namespace metal;

struct probe_in {
    float4 position [[attribute(0)]];
    float4 color [[attribute(1)]];
};
struct probe_out {
    float4 position [[position]];
    float4 color;
};

vertex probe_out probe_vertex(probe_in in [[stage_in]], constant float4x4 &mvp [[buffer(1)]])
{
    probe_out o;
    o.position = mvp * in.position;
    o.color = in.color;
    return o;
}

fragment float4 probe_fragment(probe_out in [[stage_in]], constant float4 &tint [[buffer(0)]])
{
    return in.color * tint;
}

// vertex-levels (nvgmetal_render.m): a vertex function reads a read_write texture at the level a buffer gives (the
// heap's storage images in a vertex stage); the colour carries the texel, the fragment passes it through
vertex probe_out probe_vertex_levels(uint vid [[vertex_id]], texture2d<uint, access::read_write> t [[texture(0)]],
                                     constant uint &lod [[buffer(0)]])
{
    probe_out o;
    float2 p = float2((vid << 1) & 2, vid & 2);
    o.position = float4(p * 2.0 - 1.0, 0.5, 1.0);
    o.color = float4(float(t.read(uint2(0, 0), lod).x) / 255.0, 0, 0, 1);
    return o;
}
fragment float4 probe_fragment_pass(probe_out in [[stage_in]]) { return in.color; }

// vertex-writes (nvgmetal_render.m): each of the 3 vertices stores 100 + vid into a device buffer and 200 + vid into
// texel (vid, 0) of a write texture, beside a device load (the measured configuration, pb41vs ovst)
vertex probe_out probe_vertex_writes(uint vid [[vertex_id]], device uint *out [[buffer(0)]], constant uint &base [[buffer(1)]],
                                     texture2d<uint, access::write> t [[texture(0)]])
{
    probe_out o;
    float2 p = float2((vid << 1) & 2, vid & 2);
    o.position = float4(p * 2.0 - 1.0, 0.5, 1.0);
    out[vid] = base + vid;
    t.write(uint4(base + 100 + vid, 0, 0, 0), uint2(vid, 0));
    o.color = float4(0, 1, 0, 1);
    return o;
}

// store-only (nvgmetal_render.m, M43): a vertex function that stores 500 + vid into a device buffer and loads nothing,
// one that only writes 600 + vid into a write texture, and a fragment that only reads a read_write texture
vertex probe_out probe_vertex_store(uint vid [[vertex_id]], device uint *out [[buffer(0)]])
{
    probe_out o;
    float2 p = float2((vid << 1) & 2, vid & 2);
    o.position = float4(p * 2.0 - 1.0, 0.5, 1.0);
    out[vid] = 500 + vid;
    o.color = float4(0, 1, 0, 1);
    return o;
}
vertex probe_out probe_vertex_texstore(uint vid [[vertex_id]], texture2d<uint, access::write> t [[texture(0)]])
{
    probe_out o;
    float2 p = float2((vid << 1) & 2, vid & 2);
    o.position = float4(p * 2.0 - 1.0, 0.5, 1.0);
    t.write(uint4(600 + vid, 0, 0, 0), uint2(vid, 0));
    o.color = float4(0, 1, 0, 1);
    return o;
}
fragment float4 probe_fragment_texread(float4 p [[position]], texture2d<uint, access::read_write> t [[texture(0)]])
{
    return float4(0, float(t.read(uint2(p.xy)).x) / 255.0, 0, 1);
}

// mesh-resources (nvgmetal_render.m): a mesh function emits one triangle over the target; its colour comes from a device
// buffer, a sampled texture and a storage texture read at a level a buffer gives (the heap), and each of its first 3
// threads stores 300 + tid into a device buffer and 400 + tid into a write texture
struct probe_mesh_v { float4 position [[position]]; float4 color; };
using probe_tri = metal::mesh<probe_mesh_v, void, 3, 1, metal::topology::triangle>;
[[mesh]] void probe_mesh_resources(probe_tri m, uint tid [[thread_index_in_threadgroup]],
                                   const device float4 *col [[buffer(0)]], device uint *out [[buffer(1)]],
                                   constant uint &lod [[buffer(2)]], texture2d<float> s [[texture(0)]],
                                   texture2d<uint, access::read_write> lv [[texture(1)]],
                                   texture2d<uint, access::write> w [[texture(2)]])
{
    if (tid < 3) {
        probe_mesh_v v;
        float2 p = float2((tid << 1) & 2, tid & 2);
        v.position = float4(p * 2.0 - 1.0, 0.5, 1.0);
        v.color = float4(col[0].x, s.read(uint2(0, 0)).y, float(lv.read(uint2(0, 0), lod).x) / 255.0, 1);
        m.set_vertex(tid, v);
        m.set_index(tid, tid);
        out[tid] = 300 + tid;
        w.write(uint4(400 + tid, 0, 0, 0), uint2(tid, 0));
    }
    if (tid == 0) m.set_primitive_count(1);
}
fragment float4 probe_mesh_fragment(probe_mesh_v in [[stage_in]]) { return in.color; }

// mesh-object (nvgmetal_render.m, M11): 2 object threadgroups of 4 threads; thread 0 of each reads its colour from the object
// stage's [[buffer(0)]] (set 3), puts it and the half of the target to cover in the payload, and launches one mesh threadgroup,
// which covers that half with a quad of the payload's colour
struct probe_obj_payload { float4 color; float x0; };
[[object]] void probe_object(object_data probe_obj_payload &pl [[payload]], mesh_grid_properties mgp,
                             uint tg [[threadgroup_position_in_grid]], uint tid [[thread_index_in_threadgroup]],
                             const device float4 *col [[buffer(0)]])
{
    if (tid == 0) {
        pl.color = col[tg];
        pl.x0 = tg ? 0.0 : -1.0;
        mgp.set_threadgroups_per_grid(uint3(1, 1, 1));
    }
}
// mesh-object-const (M11, bisection of the ronda 32 hang): probe_object without any resource (a constant colour per threadgroup)
[[object]] void probe_object_const(object_data probe_obj_payload &pl [[payload]], mesh_grid_properties mgp,
                                   uint tg [[threadgroup_position_in_grid]], uint tid [[thread_index_in_threadgroup]])
{
    if (tid == 0) {
        pl.color = tg ? float4(0.8, 0.6, 0.0, 1.0) : float4(0.2, 0.4, 0.6, 1.0);
        pl.x0 = tg ? 0.0 : -1.0;
        mgp.set_threadgroups_per_grid(uint3(1, 1, 1));
    }
}
// mesh-object-tg (M11): probe_object with [[threadgroup(0)]] memory sized by setObjectThreadgroupMemoryLength: each of the 4
// threads stores a quarter of the colour, thread 0 sums them after a barrier (the colour is right only if the memory is shared)
[[object]] void probe_object_tg(object_data probe_obj_payload &pl [[payload]], mesh_grid_properties mgp,
                                uint tg [[threadgroup_position_in_grid]], uint tid [[thread_index_in_threadgroup]],
                                const device float4 *col [[buffer(0)]], threadgroup float4 *sh [[threadgroup(0)]])
{
    sh[tid] = col[tg] * 0.25;
    threadgroup_barrier(mem_flags::mem_threadgroup);
    if (tid == 0) {
        pl.color = sh[0] + sh[1] + sh[2] + sh[3];
        pl.x0 = tg ? 0.0 : -1.0;
        mgp.set_threadgroups_per_grid(uint3(1, 1, 1));
    }
}
// mesh-object-tex (M11, 17-dic): probe_object with its colour from the object stage's [[texture(0)]] (read for threadgroup
// 0, sample with [[sampler(0)]] for threadgroup 1): textures in object functions
[[object]] void probe_object_tex(object_data probe_obj_payload &pl [[payload]], mesh_grid_properties mgp,
                                 uint tg [[threadgroup_position_in_grid]], uint tid [[thread_index_in_threadgroup]],
                                 texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]])
{
    if (tid == 0) {
        pl.color = tg ? t.sample(s, float2(0.75, 0.5), level(0)) : t.read(uint2(0, 0));
        pl.x0 = tg ? 0.0 : -1.0;
        mgp.set_threadgroups_per_grid(uint3(1, 1, 1));
    }
}
using probe_quad = metal::mesh<probe_mesh_v, void, 4, 2, metal::topology::triangle>;
// mesh-object-tex-both (M11): probe_object_mesh with a texture of its own at the object's index 0: its texel 0 is green
// (g = 1), so the colour stays the object's when each stage reads its own texture (the object's slots are mirrored)
[[mesh]] void probe_object_mesh_tex(probe_quad m, const object_data probe_obj_payload &pl [[payload]],
                                    uint tid [[thread_index_in_threadgroup]], texture2d<float> mt [[texture(0)]])
{
    if (tid < 4) {
        probe_mesh_v v;
        v.position = float4(pl.x0 + float(tid & 1), float(tid >> 1) * 2.0 - 1.0, 0.5, 1.0);
        v.color = float4(pl.color.rgb * mt.read(uint2(0, 0)).g, 1.0);
        m.set_vertex(tid, v);
    }
    if (tid < 6) m.set_index(tid, (tid < 3) ? tid : (tid - 2));
    if (tid == 0) m.set_primitive_count(2);
}
[[mesh]] void probe_object_mesh(probe_quad m, const object_data probe_obj_payload &pl [[payload]],
                                uint tid [[thread_index_in_threadgroup]])
{
    if (tid < 4) {
        probe_mesh_v v;
        v.position = float4(pl.x0 + float(tid & 1), float(tid >> 1) * 2.0 - 1.0, 0.5, 1.0);
        v.color = pl.color;
        m.set_vertex(tid, v);
    }
    if (tid < 6) m.set_index(tid, (tid < 3) ? tid : (tid - 2));   // 0 1 2, 1 2 3
    if (tid == 0) m.set_primitive_count(2);
}

// barycentrics (nvgmetal_render.m): a triangle covering the target, the fragment returns its barycentric coordinates
vertex float4 probe_vertex_big(uint vid [[vertex_id]])
{
    float2 p = float2((vid << 1) & 2, vid & 2);
    return float4(p * 2.0 - 1.0, 0.5, 1.0);
}
fragment float4 probe_fragment_bary(float3 b [[barycentric_coord]]) { return float4(b, 1.0); }

// stencil-export (nvgmetal_render.m): the fragment exports stencil x / 4 (the column group) with a black colour; a
// second draw paints green where the stencil equals 5
struct probe_so { float4 c [[color(0)]]; uint s [[stencil]]; };
fragment probe_so probe_fragment_stencil(float4 p [[position]]) { probe_so o; o.c = float4(0, 0, 0, 1); o.s = uint(p.x) / 4; return o; }
fragment float4 probe_fragment_green(float4 p [[position]]) { return float4(0, 1, 0, 1); }

// sample-positions (nvgmetal_render.m, M9): two triangles from a buffer of NDC positions (a quad whose right edge is at
// x = 32.5 pixels of a 64-wide target)
vertex float4 probe_vertex_pos(device const float2 *p [[buffer(0)]], uint vid [[vertex_id]]) { return float4(p[vid], 0.5, 1.0); }

// rog (nvgmetal_render.m): a read-modify-write of a storage texture in a raster order group, by 8 instances of a
// triangle covering the target: each pixel adds 1 eight times, ordered (8 everywhere)
fragment void probe_fragment_rog(float4 p [[position]], texture2d<uint, access::read_write> t [[texture(0), raster_order_group(0)]])
{
    uint2 q = uint2(p.xy);
    t.write(t.read(q) + uint4(1), q);
}

// rogbuf (nvgmetal_render.m): the same read-modify-write on a device buffer in a raster order group (8 everywhere)
fragment void probe_fragment_rogbuf(float4 p [[position]], device uint *b [[buffer(0), raster_order_group(0)]])
{
    uint i = uint(p.x) + 64 * uint(p.y);
    b[i] = b[i] + 1;
}

// amplification (nvgmetal_render.m, M10): two views; view 0 red, view 1 green (the view index read in the vertex
// function and in the fragment function)
struct probe_amp_out { float4 p [[position]]; float4 c; };
vertex probe_amp_out probe_vertex_amp(uint vid [[vertex_id]], ushort view [[amplification_id]])
{
    probe_amp_out o;
    float2 q = float2((vid << 1) & 2, vid & 2);
    o.p = float4(q * 2.0 - 1.0, 0.5, 1.0);
    o.c = view == 0 ? float4(1, 0, 0, 1) : float4(0, 1, 0, 1);
    return o;
}
fragment float4 probe_fragment_amp(probe_amp_out i [[stage_in]], ushort view [[amplification_id]])
{
    return float4(i.c.rg, float(view) * 0.5, 1.0);
}

// texenv (ronda 59: ANGLE's fragment shaders in Brave/ChatGPT): the texture and sampler kept in private memory, a struct
// of references passed to a function that is not inlined, as ANGLE's ANGLE_TextureEnv; each pixel samples its texel
struct probe_texenv { thread texture2d<float> &t; thread sampler &s; };
__attribute__((noinline)) static float4 probe_texenv_body(thread probe_texenv &e, float2 uv) { return e.t.sample(e.s, uv); }
fragment float4 probe_fragment_texenv(float4 p [[position]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]])
{
    probe_texenv e{t, s};
    return probe_texenv_body(e, p.xy / 64.0);
}
