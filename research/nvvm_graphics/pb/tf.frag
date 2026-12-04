#version 450
// pb22: interface twin of g3.frag (same inputs, gl_FragCoord, same output), trivial code
layout(location = 0) in vec2 uv;
layout(location = 1) flat in uint k;
layout(location = 0) out uint o;
void main() { o = uint(gl_FragCoord.x) * 0u + k * 0u + uint(uv.x) * 0u; }
