#version 450
// pb32 (P17): writes depth
layout(location = 0) in vec4 o0;
layout(location = 0) out vec4 c0;
void main() { c0 = o0; gl_FragDepth = o0.x; }
