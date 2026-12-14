#version 450
// pb32c (P17): reads gl_FragCoord.z and a flat o0
layout(location = 0) flat in vec4 o0;
layout(location = 0) out vec4 c0;
void main() { c0 = o0 + gl_FragCoord.z; }
