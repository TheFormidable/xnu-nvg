#include <metal_stdlib>
using namespace metal;
// bisection (webgl/msl): a trivial fragment function with r2's interface (position.xy, the flat uint, the noperspective float4)
struct I { uint k [[user(locn0)]] [[flat]]; float4 c [[user(locn1)]] [[center_no_perspective]]; };
fragment float4 tf_main(float4 pos [[position]], I i [[stage_in]]) { return i.c * float(i.k) + float4(pos.xy, 0.0, 0.0); }
