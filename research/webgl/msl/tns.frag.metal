#include <metal_stdlib>
using namespace metal;
// get_num_samples() as ANGLE's alpha-to-coverage emulation reads it on WebGL fragments
struct FIn { float v [[user(locn0)]]; };
fragment float4 main0(FIn i [[stage_in]]) { return float4(i.v, float(get_num_samples()) * 0.25, 0.0, 1.0); }
