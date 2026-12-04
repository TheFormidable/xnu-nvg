#version 450
// pb32 (P17): an unsigned integer render target 0, a float render target 1
layout(location = 0) in vec4 o0;
layout(location = 0) out uvec4 c0;
layout(location = 1) out vec4 c1;
void main() { c0 = uvec4(o0 * 255.0); c1 = o0; }
