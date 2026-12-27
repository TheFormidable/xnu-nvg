// SPDX-License-Identifier: GPL-3.0-only
#version 450
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_scalar_block_layout : require
// pb47 (layout "mutable"): a fragment function reading a texel buffer through its set 1 binding 35 and writing one (482)
layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11; };
layout(set = 1, binding = 640, scalar) uniform T { uint64_t t[31]; };
layout(set = 1, binding = 35) uniform textureBuffer tb;
layout(set = 1, binding = 482, r32ui) uniform uimageBuffer ib;
layout(location = 0) in vec4 col;
layout(location = 0) out vec4 o;
void main() {
    int k = int(gl_FragCoord.x);
    imageStore(ib, k, uvec4(floatBitsToUint(col.x)));
    o = col + texelFetch(tb, k);
}
