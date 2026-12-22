#include <metal_stdlib>
using namespace metal;
struct V { float4 p [[position]]; };
vertex V vs(uint i [[vertex_id]], constant float &z [[buffer(0)]]) {
  float2 q[3] = { float2(-0.8,-0.8), float2(0.8,-0.8), float2(0.0,0.8) }; V o; o.p = float4(q[i], z, 1); return o; }
fragment float4 fs() { return float4(1,0,0,1); }
