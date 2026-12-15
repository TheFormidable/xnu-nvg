#version 450
// fsi_baseline: each fragment adds 1 to its pixel's word (buf, fsi, coherent), 8 instances: 8 everywhere when ordered
#extension GL_ARB_fragment_shader_interlock : require
layout(pixel_interlock_ordered) in;
#extension GL_EXT_buffer_reference : require
layout(buffer_reference, std430) coherent buffer B { uint v[]; };
layout(push_constant) uniform P { B b; };
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    beginInvocationInterlockARB();
    uint i = uint(p.x + 64 * p.y); b.v[i] = b.v[i] + 1u;
    endInvocationInterlockARB();
}
