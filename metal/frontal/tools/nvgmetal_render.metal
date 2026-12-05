// SPDX-License-Identifier: Apache-2.0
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
