// SPDX-License-Identifier: GPL-3.0-only
// Our own heavy volume shader for run.sh: a raymarched gyroid clipped to a sphere.
#include <metal_stdlib>
using namespace metal;
struct VOut { float4 position [[position]]; float2 uv [[user(locn0)]]; };
static float field(float3 p) {
    float g = dot(sin(p * 6.0), cos(p.yzx * 6.0));
    return max(abs(g) / 6.0 - 0.03, length(p) - 1.0);
}
fragment float4 vsbm_frag(VOut in [[stage_in]]) {
    float3 ro = float3(0.0, 0.0, -2.5), rd = normalize(float3(in.uv, 1.8));
    float t = 0.0;
    int i = 0;
    for (; i < 160; i++) {
        float d = field(ro + rd * t);
        if (d < 0.001 || t > 5.0) break;
        t += d * 0.6;
    }
    if (t > 5.0) return float4(0.0, 0.0, 0.0, 1.0);
    float3 p = ro + rd * t, e = float3(0.002, 0.0, 0.0);
    float3 n = normalize(float3(field(p + e.xyy) - field(p - e.xyy),
                                field(p + e.yxy) - field(p - e.yxy),
                                field(p + e.yyx) - field(p - e.yyx)));
    float l = max(dot(n, normalize(float3(0.5, 0.7, -0.6))), 0.0);
    return float4(float3(0.15 + 0.85 * l) * (1.0 - float(i) / 320.0), 1.0);
}
