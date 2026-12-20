#version 450
// 20-dic oracle: a fragment function that only reads a storage texture of its set (1, 481): no store, no device memory
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_scalar_block_layout : require
layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11; };
layout(set = 1, binding = 640, scalar) uniform T { uint64_t t[31]; };
layout(set = 1, binding = 481, r32ui) uniform readonly uimage2D im;
layout(location = 0) in vec4 col;
layout(location = 0) out vec4 o;
void main() {
    o = col * float(imageLoad(im, ivec2(gl_FragCoord.xy)).x + r6);
}
