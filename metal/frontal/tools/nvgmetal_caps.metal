// SPDX-License-Identifier: GPL-3.0-only
// NVGMetal's capability probe (nvgmetal_caps.m, package P6): what a claim of metal/caps/nvgmetal-caps.json needs before
// it is ON. Compiled by Apple's Metal compiler on the CPU.
#include <metal_stdlib>
using namespace metal;

// ---- indirect draws: a rectangle per instance; the colour says which instance, a wrong vertex block paints magenta ----
struct quad_out {
    float4 position [[position]];
    float4 color [[flat]];
};

vertex quad_out caps_quad_vertex(uint vid [[vertex_id]], uint iid [[instance_id]], constant uint &want_block [[buffer(0)]])
{
    const float2 corner[6] = { float2(0, 0), float2(1, 0), float2(1, 1), float2(0, 0), float2(1, 1), float2(0, 1) };
    float2 c = corner[vid % 6];
    float x0 = -1, x1 = 1;
    float4 color = float4(1, 1, 1, 1);
    if (iid == 1) { x1 = 0; color = float4(1, 0, 0, 1); }        // left half, red
    else if (iid == 2) { x0 = 0; color = float4(0, 1, 0, 1); }   // right half, green
    else if (iid == 3) { color = float4(0, 0, 1, 1); }           // everything, blue
    if (vid / 6 != want_block) color = float4(1, 0, 1, 1);       // vertexStart / baseVertex not applied
    quad_out o;
    o.position = float4(mix(x0, x1, c.x), c.y * 2 - 1, 0.5, 1);
    o.color = color;
    return o;
}

fragment float4 caps_color_fragment(quad_out in [[stage_in]]) { return in.color; }

// the indirect arguments written by the GPU: MTLDrawPrimitivesIndirectArguments { 6, 2, 0, 1 }
kernel void caps_make_args(device uint *a [[buffer(0)]], uint tid [[thread_position_in_grid]])
{
    if (tid == 0) { a[0] = 6; a[1] = 2; a[2] = 0; a[3] = 1; }
}

// ---- MSAA: the lower-left half of the target (x + y < 0 in clip space), white ----
struct tri_out {
    float4 position [[position]];
};

vertex tri_out caps_half_vertex(uint vid [[vertex_id]])
{
    const float2 p[3] = { float2(-1, -1), float2(1, -1), float2(-1, 1) };
    tri_out o;
    o.position = float4(p[vid], 0.5, 1);
    return o;
}

fragment float4 caps_white_fragment(tri_out in [[stage_in]]) { return float4(1, 1, 1, 1); }

// ---- read-write textures: every texel read, transformed and written back by the same thread ----
kernel void caps_rw_float(texture2d<float, access::read_write> t [[texture(0)]], uint2 gid [[thread_position_in_grid]])
{
    if (gid.x >= t.get_width() || gid.y >= t.get_height()) return;
    float4 v = t.read(gid);
    t.write(v * 0.5f + 0.25f, gid);
}

kernel void caps_rw_uint(texture2d<uint, access::read_write> t [[texture(0)]], uint2 gid [[thread_position_in_grid]])
{
    if (gid.x >= t.get_width() || gid.y >= t.get_height()) return;
    uint4 v = t.read(gid);
    t.write(v * 3u + 1u, gid);
}

kernel void caps_rw_int(texture2d<int, access::read_write> t [[texture(0)]], uint2 gid [[thread_position_in_grid]])
{
    if (gid.x >= t.get_width() || gid.y >= t.get_height()) return;
    int4 v = t.read(gid);
    t.write(v * -2 + 1, gid);
}

// the same from a fragment function (Tier 1 covers both stages): one fragment per texel of a full-target triangle
vertex tri_out caps_full_vertex(uint vid [[vertex_id]])
{
    const float2 p[3] = { float2(-1, -1), float2(3, -1), float2(-1, 3) };
    tri_out o;
    o.position = float4(p[vid], 0.5, 1);
    return o;
}

fragment float4 caps_rw_fragment(tri_out in [[stage_in]], texture2d<float, access::read_write> t [[texture(0)]])
{
    uint2 p = uint2(in.position.xy);
    float4 v = t.read(p);
    t.write(v * 0.5f + 0.25f, p);
    return float4(0, 0, 0, 1);
}
