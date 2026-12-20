#version 450
// 20-dic oracle: a vertex function that stores to device memory and loads none (the S3 state nvg_shader refused)
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_scalar_block_layout : require
layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11; };
layout(set = 0, binding = 640, scalar) uniform T { uint64_t t[31]; };
layout(buffer_reference, scalar) buffer P { vec4 v[]; };
layout(location = 0) out vec4 col;
void main() {
    P p = P(t[0]);
    p.v[gl_VertexIndex + 64] = vec4(float(r6));
    col = vec4(1.0);
    gl_Position = vec4(float(gl_VertexIndex & 1), float(gl_VertexIndex >> 1), 0.0, 1.0);
}
