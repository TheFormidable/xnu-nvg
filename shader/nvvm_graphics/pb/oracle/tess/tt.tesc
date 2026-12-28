// SPDX-License-Identifier: GPL-3.0-only
#version 450
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_scalar_block_layout : require
// pb48: tessellation control of a triangle patch (3 control points; Metal's MTLTriangleTessellationFactors: 3 edge, 1 inside)
layout(vertices = 3) out;
layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11; };
layout(set = 0, binding = 640, scalar) uniform T { uint64_t t[31]; };
layout(buffer_reference, scalar) buffer F { float v[]; };
layout(location = 0) in vec4 cpin[];
layout(location = 0) out vec4 cpout[];
void main() {
    cpout[gl_InvocationID] = cpin[gl_InvocationID];
    gl_out[gl_InvocationID].gl_Position = gl_in[gl_InvocationID].gl_Position;
    if (gl_InvocationID == 0) {
        F f = F(t[1]);
        uint b = gl_PrimitiveID * 4u;
        gl_TessLevelOuter[0] = f.v[b]; gl_TessLevelOuter[1] = f.v[b + 1u]; gl_TessLevelOuter[2] = f.v[b + 2u];
        gl_TessLevelInner[0] = f.v[b + 3u];
    }
}
