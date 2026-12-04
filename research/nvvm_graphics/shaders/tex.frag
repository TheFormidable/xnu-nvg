#version 450
layout(set = 0, binding = 1) uniform sampler2D t;
layout(location = 0) out vec4 o;
void main() { o = texture(t, gl_FragCoord.xy * (1.0 / 64.0)); }
