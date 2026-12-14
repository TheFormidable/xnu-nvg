#include <metal_stdlib>
using namespace metal;
// bisection (webgl/msl): a trivial fragment function with r0/r1's interface
struct I { uint k [[user(locn0)]] [[flat]]; float4 c [[user(locn1)]] [[center_no_perspective]]; float2 t [[user(locn2)]]; float a [[user(locn3)]]; float b [[user(locn4)]]; };
fragment float4 tf_main(float4 pos [[position]], I i [[stage_in]]) { return i.c * float(i.k) + float4(pos.xy + i.t, i.a, i.b); }
