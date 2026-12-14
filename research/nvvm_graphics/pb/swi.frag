#version 450
// pb32d (P17): reads sv2.vert's five varyings and gl_FragCoord.xy (research/webgl/msl tv1+tf1, refused cold)
layout(location = 0) flat in uint k;
layout(location = 1) noperspective in vec4 c;
layout(location = 2) in vec2 t;
layout(location = 3) in float a;
layout(location = 4) in float b;
layout(location = 0) out vec4 c0;
void main() { c0 = c * float(k) + vec4(gl_FragCoord.xy + t, a, b); }
