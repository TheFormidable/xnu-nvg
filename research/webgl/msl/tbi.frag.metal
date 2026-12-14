#include <metal_stdlib>
using namespace metal;
struct FIn { float v [[user(locn0)]]; };
fragment float4 main0(FIn i [[stage_in]]) { return float4(i.v, 0.0, 0.0, 1.0); }
