#version 450
// pb32b (P17): reads gl_FragCoord.zw (the case nvg_glvc_state leaves unmeasured) and o1
layout(location = 1) in vec4 o1;
layout(location = 0) out vec4 c0;
void main() { c0 = o1 + vec4(gl_FragCoord.zw, 0.0, 0.0); }
