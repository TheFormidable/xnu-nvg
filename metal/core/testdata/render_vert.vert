// SPDX-License-Identifier: GPL-3.0-only
// Host test of nvg_render (test_render.c): a stand-in for a vertex function air2nvvm builds against the graphics layout
// (nvg_render.h): [[stage_in]] attributes through Vulkan's vertex input (location = Metal attribute index),
// [[buffer(n)]] = entry n of the vertex stage's address table (set 0 binding 640).
//   attribute 0: float4 position, attribute 1: float4 color, attribute 2: float2 per-instance offset
//   [[buffer(2)]]: { float scale; } (setVertexBytes)
// Regenerate test_render_spv.h: sh gen_render_spv.sh
#version 460
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer F32 { float v[]; };
layout(set = 0, binding = 640, std140) uniform Table { uvec4 a[16]; } table;
layout(location = 0) in vec4 pos;
layout(location = 1) in vec4 col;
layout(location = 2) in vec2 inst_off;
layout(location = 0) out vec4 v_col;

uint64_t entry(uint n) {
    uvec4 q = table.a[n >> 1];
    uvec2 h = (n & 1u) == 0u ? q.xy : q.zw;
    return packUint2x32(h);
}

void main() {
    float scale = F32(entry(2)).v[0];
    gl_Position = vec4(pos.xy * scale + inst_off, pos.z, 1.0);
    gl_PointSize = 1.0;
    v_col = col;
}
