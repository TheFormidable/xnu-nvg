// SPDX-License-Identifier: GPL-3.0-only
// Reference audit, second part (docs/AUDITORIA-REFERENCIA.md M5, M8, M10): compiled on the Mac by build_audit.sh.
#include <metal_stdlib>
using namespace metal;

// M8: a kernel's [[stage_in]] (MTLStageInputOutputDescriptor)
struct si { float4 a [[attribute(0)]]; uint2 b [[attribute(1)]]; half2 c [[attribute(2)]]; };
kernel void m_stagein(si in [[stage_in]], device float4 *o [[buffer(3)]], uint i [[thread_position_in_grid]]) {
    o[i] = in.a + float4(float(in.b.x), float(in.b.y), float(in.c.x), float(in.c.y));
}

// M5: visible functions called through a visible function table
[[visible]] float m_twice(float x) { return 2.0f * x; }
[[visible]] float m_plus1(float x) { return x + 1.0f; }
kernel void m_vft(visible_function_table<float(float)> t [[buffer(0)]], device float *o [[buffer(1)]],
                  constant uint &which [[buffer(2)]], uint i [[thread_position_in_grid]]) {
    o[i] = t[which](float(i));
}

// M10: vertex amplification (amplification_id / amplification_count)
struct ao { float4 p [[position]]; uint layer [[render_target_array_index]]; float4 c; };
vertex ao m_amp(uint vid [[vertex_id]], ushort aid [[amplification_id]], ushort an [[amplification_count]]) {
    ao o; float2 q = float2((vid << 1) & 2, vid & 2);
    o.p = float4(q * 2.0 - 1.0, 0.5, 1.0); o.layer = aid; o.c = float4(float(aid) / float(an), 0, 0, 1); return o;
}
