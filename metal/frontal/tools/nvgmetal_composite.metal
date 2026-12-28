// SPDX-License-Identifier: GPL-3.0-only
// NVGMetal's composite probe (nvgmetal_composite.m): what Core Animation's compositor asks of a render encoder, in
// the small. A quad (positions and texture coordinates in a vertex buffer, read by vertex_id) placed by a scale and
// offset in setVertexBytes; a fragment that returns a premultiplied color from setFragmentBytes, and one that samples a
// layer's texture times an opacity. Compiled by Apple's Metal compiler on the CPU.
#include <metal_stdlib>
using namespace metal;

struct comp_out {
    float4 position [[position]];
    float2 uv;
};

vertex comp_out comp_vertex(uint vid [[vertex_id]], constant float4 *quad [[buffer(0)]], constant float4 &xf [[buffer(1)]])
{
    float4 q = quad[vid];
    comp_out o;
    o.position = float4(q.xy * xf.xy + xf.zw, 0.5, 1);
    o.uv = q.zw;
    return o;
}

fragment float4 comp_color(comp_out in [[stage_in]], constant float4 &color [[buffer(0)]])
{
    return color;
}

fragment float4 comp_texture(comp_out in [[stage_in]], texture2d<float> layer [[texture(0)]], sampler s [[sampler(0)]],
                             constant float4 &opacity [[buffer(0)]])
{
    return layer.sample(s, in.uv) * opacity.x;
}
