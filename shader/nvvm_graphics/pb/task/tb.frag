#version 450
layout(location = 0) flat in uint code;
layout(set = 0, binding = 2, r32ui) uniform writeonly uimage2D img;
void main() { imageStore(img, ivec2(gl_FragCoord.xy), uvec4(code)); }
