#version 450
layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11; };
layout(location = 0) flat in vec4 col;
layout(location = 0) out vec4 o;
void main() { o = col; }
