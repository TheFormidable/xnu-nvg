#include <metal_stdlib>
using namespace metal;
// bisection (webgl/msl): r2's interface plus a float at locn2
struct I { uint k [[user(locn0)]] [[flat]]; float4 c [[user(locn1)]] [[center_no_perspective]]; float a [[user(locn2)]]; };
fragment float4 tf_main(float4 pos [[position]], I i [[stage_in]]) { return i.c * float(i.k) + float4(pos.xy, 0.0, 0.0) + float4(i.a); }
