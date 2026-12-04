#version 450
// pb22: interface twin of g3.vert (same outputs), trivial code
layout(location = 0) out vec2 uv;
layout(location = 1) flat out uint k;
void main() { uv = vec2(0.0); k = 0u; gl_Position = vec4(0.0); }
