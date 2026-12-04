#version 450
// pb23: interface twin of g3.frag that reads exactly what g3.frag reads, live (gl_FragCoord.xy, uv.x, k), other code
layout(location = 0) in vec2 uv;
layout(location = 1) flat in uint k;
layout(location = 0) out uint o;
void main() { o = uint(gl_FragCoord.x) ^ uint(gl_FragCoord.y) ^ k ^ uint(uv.x > 0.5); }
