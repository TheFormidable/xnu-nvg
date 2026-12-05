#version 450
// pb41 oracle: a fragment function with its own argument set (set 1): address table at 640, sampled texture 32+n,
// sampler 160+n; the heap's sampled images, samplers and uniform texel buffers
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_shader_explicit_arithmetic_types_int64 : require
#extension GL_EXT_scalar_block_layout : require
#extension GL_EXT_nonuniform_qualifier : require
layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11; };
layout(set = 1, binding = 640, scalar) uniform T { uint64_t t[31]; };
layout(set = 1, binding = 34) uniform texture2D tx;
layout(set = 1, binding = 162) uniform sampler sm;
layout(set = 2, binding = 0) uniform texture2D ht[];
layout(set = 2, binding = 1) uniform sampler hs[];
layout(set = 2, binding = 3) uniform textureBuffer hu[];
layout(buffer_reference, scalar) buffer U { vec4 v[]; };
layout(location = 0) in vec4 col;
layout(location = 0) out vec4 o;
void main() {
    U a = U(t[2]);
    uint k = uint(gl_FragCoord.x);
    o = col * a.v[0] + texture(sampler2D(tx, sm), gl_FragCoord.xy / 64.0)
        + texture(sampler2D(ht[nonuniformEXT(r4)], hs[nonuniformEXT(r5)]), gl_FragCoord.xy / 64.0) + texelFetch(hu[r4], int(k));
}
