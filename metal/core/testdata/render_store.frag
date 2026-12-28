// SPDX-License-Identifier: GPL-3.0-only
// Host test of nvg_render: a fragment function with no colour output (C-126, WebGL2 passes that only write resources).
// [[buffer(0)]] of the fragment stage's table (set 1 binding 640) is a uint array of 64 x 64; each fragment writes its
// pixel's word.
#version 460
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
layout(buffer_reference, std430, buffer_reference_align = 4) buffer U32 { uint v[]; };
layout(set = 1, binding = 640, std140) uniform Table { uvec4 a[16]; } table;
layout(location = 0) in vec4 v_col;

uint64_t entry(uint n) {
    uvec4 q = table.a[n >> 1];
    uvec2 h = (n & 1u) == 0u ? q.xy : q.zw;
    return packUint2x32(h);
}

void main() {
    U32 o = U32(entry(0));
    uvec2 p = uvec2(gl_FragCoord.xy);
    o.v[p.y * 64u + p.x] = 0xC0FFEE00u | p.x;
}
