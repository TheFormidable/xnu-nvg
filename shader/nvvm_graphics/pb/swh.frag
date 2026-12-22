#version 450
// pb32c (P17): reads gl_FragCoord.z alone

layout(location = 0) out vec4 c0;
void main() { c0 = vec4(gl_FragCoord.z); }
