// SPDX-License-Identifier: GPL-3.0-only
// Our own heavy volume shader for run.sh: a fullscreen triangle.
#include <metal_stdlib>
using namespace metal;
struct VOut { float4 position [[position]]; float2 uv [[user(locn0)]]; };
vertex VOut vsbm_vert(uint vid [[vertex_id]]) {
    VOut o;
    float2 q = float2((vid << 1) & 2, vid & 2);
    o.position = float4(q * 2.0 - 1.0, 0.0, 1.0);
    o.uv = q * 2.0 - 1.0;
    return o;
}
