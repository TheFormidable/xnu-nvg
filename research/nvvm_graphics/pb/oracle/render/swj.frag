#version 450
// pb32d (P17): sv2.vert's first two varyings and gl_FragCoord.xy only (tv2+tf2, taken cold)
layout(location = 0) flat in uint k;
layout(location = 1) noperspective in vec4 c;
layout(location = 0) out vec4 c0;
void main() { c0 = c * float(k) + vec4(gl_FragCoord.xy, 0.0, 0.0); }
