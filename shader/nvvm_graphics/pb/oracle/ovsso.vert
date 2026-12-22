#version 450
// 20-dic oracle: a vertex function that writes a storage texture (set 0, 480+n) and loads no device memory
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_scalar_block_layout : require
layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11; };
layout(set = 0, binding = 640, scalar) uniform T { uint64_t t[31]; };
layout(set = 0, binding = 480, r32ui) uniform uimage2D st;
layout(location = 0) out vec4 col;
void main() {
    imageStore(st, ivec2(gl_VertexIndex, 0), uvec4(r6 + uint(t[1])));
    col = vec4(1.0);
    gl_Position = vec4(float(gl_VertexIndex & 1), float(gl_VertexIndex >> 1), 0.0, 1.0);
}
