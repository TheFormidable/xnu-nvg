// SPDX-License-Identifier: GPL-3.0-only
#version 450
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_scalar_block_layout : require
// pb48 variants: the vertex stage with a second per-control-point output (location 1), as tv.vert otherwise
layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11; };
layout(set = 0, binding = 640, scalar) uniform T { uint64_t t[31]; };
layout(buffer_reference, scalar) buffer P { vec4 v[]; };
layout(location = 0) out vec4 cp;
layout(location = 1) out vec4 cp2;
void main() {
    P p = P(t[0]);
    cp = p.v[gl_VertexIndex];
    cp2 = vec4(float(gl_VertexIndex), cp.xy, 1.0);
    gl_Position = vec4(cp.xy, 0.0, 1.0);
}
