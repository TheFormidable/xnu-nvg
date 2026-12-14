#version 450
// pb32b (P17): reads gl_FragCoord.xyzw and a noperspective o1 (Brave/Graphite fragments refused with depth, research/webgl/k1e.tgz)
layout(location = 1) noperspective in vec4 o1;
layout(location = 0) out vec4 c0;
void main() { c0 = o1 * gl_FragCoord; }
