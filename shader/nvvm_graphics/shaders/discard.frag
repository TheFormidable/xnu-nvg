#version 450
layout(location = 0) out vec4 o;
void main() { if (gl_FragCoord.x < 8.0) discard; o = vec4(0.0, 1.0, 0.0, 1.0); }
