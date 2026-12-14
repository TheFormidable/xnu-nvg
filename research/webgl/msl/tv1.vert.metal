#include <metal_stdlib>
using namespace metal;
// bisection (webgl/msl): a trivial vertex function with r0/r1's interface
struct O { float4 p [[position]]; uint k [[user(locn0)]] [[flat]]; float4 c [[user(locn1)]] [[center_no_perspective]]; float2 t [[user(locn2)]]; float a [[user(locn3)]]; float b [[user(locn4)]]; };
vertex O tv_main(uint vid [[vertex_id]]) { O o; float2 q = float2((vid << 1) & 2, vid & 2); o.p = float4(q * 2.0 - 1.0, 0.0, 1.0); o.k = vid; o.c = float4(q, 0.0, 1.0); o.t = q; o.a = q.x; o.b = q.y; return o; }
