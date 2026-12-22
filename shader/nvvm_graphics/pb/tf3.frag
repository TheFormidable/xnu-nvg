#version 450
// pb23: tf2 plus uv.y: one more component read than g3.frag
layout(location = 0) in vec2 uv;
layout(location = 1) flat in uint k;
layout(location = 0) out uint o;
void main() { o = uint(gl_FragCoord.x) ^ uint(gl_FragCoord.y) ^ k ^ uint(uv.x > 0.5) ^ uint(uv.y > 0.5); }
