#include <metal_stdlib>
using namespace metal;
struct V { float4 p [[position]]; float4 c; float2 uv; };
vertex V vs(uint i [[vertex_id]], constant float2 *pos [[buffer(0)]]) { V o; o.p=float4(pos[i],0,1); o.c=float4(1,0,1,1); o.uv=pos[i]; return o; }
struct O2 { float4 a [[color(0)]]; float4 b [[color(1)]]; };
fragment O2 fs_both(V in [[stage_in]]) { O2 o; o.a=in.c; o.b=float4(0.5,0.25,2,1); return o; }
fragment float4 fs_one(V in [[stage_in]]) { return in.c; }
struct O1b { float4 b [[color(1)]]; };
fragment O1b fs_second(V in [[stage_in]]) { O1b o; o.b=float4(0.5,0.25,2,1); return o; }
