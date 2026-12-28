// SPDX-License-Identifier: GPL-3.0-only
#version 450
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_scalar_block_layout : require
// pb48: the fragment function of a tessellated draw
layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11; };
layout(location = 0) in vec4 col;
layout(location = 0) out vec4 o;
void main() {
#ifdef FSXY   // pb52: the fragment reads two components of the evaluation stage's output less
    o = vec4(col.xy, 0.0, 1.0);
#else
    o = col;
#endif
}
