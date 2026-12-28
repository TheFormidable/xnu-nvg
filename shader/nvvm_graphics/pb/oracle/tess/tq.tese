// SPDX-License-Identifier: GPL-3.0-only
#version 450
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_scalar_block_layout : require
// pb48: the post-tessellation vertex function of a quad patch (Metal's [[patch(quad, 4)]]): gl_TessCoord interpolates
// the control points
layout(quads, fractional_odd_spacing, ccw) in;
layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11; };
layout(set = 0, binding = 640, scalar) uniform T { uint64_t t[31]; };
layout(location = 0) in vec4 cp[];
layout(location = 0) out vec4 col;
void main() {
    vec2 uv = gl_TessCoord.xy;
    vec4 a = mix(cp[0], cp[1], uv.x), b = mix(cp[3], cp[2], uv.x);
    vec4 p = mix(a, b, uv.y);
    col = vec4(uv, float(gl_PrimitiveID), float(r0));
    gl_Position = vec4(p.xy, 0.0, 1.0);
}
