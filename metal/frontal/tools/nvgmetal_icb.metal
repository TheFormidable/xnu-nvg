// SPDX-License-Identifier: GPL-3.0-only
// NVGMetal's indirect command buffer probe (nvgmetal_icb.m): a vertex function that reads positions and a color from
// buffers, a fragment function that passes the color on, and a kernel out[i] = i * mul + add. Compiled by Apple's Metal
// compiler on the CPU.
#include <metal_stdlib>
using namespace metal;

struct icb_out {
    float4 position [[position]];
    float4 color;
};

vertex icb_out icb_vertex(uint vid [[vertex_id]], const device float4 *pos [[buffer(0)]], constant float4 &color [[buffer(1)]])
{
    icb_out o;
    o.position = pos[vid];
    o.color = color;
    return o;
}

fragment float4 icb_fragment(icb_out in [[stage_in]])
{
    return in.color;
}

kernel void icb_kernel(device uint *out [[buffer(0)]], constant uint2 &ma [[buffer(1)]], uint i [[thread_position_in_grid]])
{
    out[i] = i * ma.x + ma.y;
}
