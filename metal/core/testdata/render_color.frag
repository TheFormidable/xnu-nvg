// SPDX-License-Identifier: GPL-3.0-only
// Host test of nvg_render: a fragment function's stand-in. [[buffer(0)]] of the fragment stage's table (set 1 binding
// 640) is a float4 tint (setFragmentBytes); the output is the interpolated color times the tint.
#version 460
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
layout(buffer_reference, std430, buffer_reference_align = 4) readonly buffer F32 { float v[]; };
layout(set = 1, binding = 640, std140) uniform Table { uvec4 a[16]; } table;
layout(location = 0) in vec4 v_col;
layout(location = 0) out vec4 o;

uint64_t entry(uint n) {
    uvec4 q = table.a[n >> 1];
    uvec2 h = (n & 1u) == 0u ? q.xy : q.zw;
    return packUint2x32(h);
}

void main() {
    F32 t = F32(entry(0));
    o = v_col * vec4(t.v[0], t.v[1], t.v[2], t.v[3]);
}
