// SPDX-License-Identifier: GPL-3.0-only
#version 450
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_scalar_block_layout : require
// pb48 variants: the fragment function reading a second interpolant (location 1)
layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11; };
layout(location = 0) in vec4 col;
layout(location = 1) in vec4 col2;
layout(location = 0) out vec4 o;
void main() { o = col + col2; }
