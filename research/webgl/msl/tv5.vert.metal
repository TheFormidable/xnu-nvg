#include <metal_stdlib>
using namespace metal;
// bisection (webgl/msl): r2's interface plus a float4 at locn2
struct O { float4 p [[position]]; uint k [[user(locn0)]] [[flat]]; float4 c [[user(locn1)]] [[center_no_perspective]]; float4 t [[user(locn2)]]; };
vertex O tv_main(uint vid [[vertex_id]]) { O o; float2 q = float2((vid << 1) & 2, vid & 2); o.p = float4(q * 2.0 - 1.0, 0.0, 1.0); o.k = vid; o.c = float4(q, 0.0, 1.0); o.t = float4(q, 1.0, 1.0); return o; }
