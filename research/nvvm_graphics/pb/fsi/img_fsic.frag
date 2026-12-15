#version 450
// fsi_baseline: each fragment adds 1 to its pixel's word (img, fsi, coherent), 8 instances: 8 everywhere when ordered
#extension GL_ARB_fragment_shader_interlock : require
layout(pixel_interlock_ordered) in;
layout(set = 0, binding = 0, r32ui) coherent uniform uimage2D im;
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    beginInvocationInterlockARB();
    imageStore(im, p, uvec4(imageLoad(im, p).x + 1u, 0, 0, 0));
    endInvocationInterlockARB();
}
