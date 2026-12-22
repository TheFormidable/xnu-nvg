#version 450
// fsi_baseline: each fragment adds 1 to its pixel's word (img, plain), 8 instances: 8 everywhere when ordered
layout(set = 0, binding = 0, r32ui) uniform uimage2D im;
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    imageStore(im, p, uvec4(imageLoad(im, p).x + 1u, 0, 0, 0));
}
