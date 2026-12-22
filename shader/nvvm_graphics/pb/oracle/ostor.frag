#version 450
// pb41 oracle: a fragment function writing a storage texture of its argument set (set 1 binding 480+n), as air2nvvm
// binds a written [[texture(n)]] in a fragment function (needs fragmentStoresAndAtomics)
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_scalar_block_layout : require
layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11; };
layout(set = 1, binding = 640, scalar) uniform T { uint64_t t[31]; };
layout(set = 1, binding = 481, r32ui) uniform uimage2D im;
layout(location = 0) in vec4 col;
layout(location = 0) out vec4 o;
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    uint v = imageLoad(im, p).x;
    imageStore(im, p, uvec4(v + uint(t[3]) + r6, 0, 0, 0));
    o = col;
}
