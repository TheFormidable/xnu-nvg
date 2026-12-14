#version 450
// pb32c (P17): reads gl_FragCoord.z and o2
layout(location = 2) in vec4 o2;
layout(location = 0) out vec4 c0;
void main() { c0 = o2 + gl_FragCoord.z; }
