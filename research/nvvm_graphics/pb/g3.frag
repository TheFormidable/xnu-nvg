#version 450
// pb22: g.frag's words, (x + 64*y)*3 + 1, through g3.vert's varyings (k = 7; uv is read and cancels)
layout(location = 0) in vec2 uv;
layout(location = 1) flat in uint k;
layout(location = 0) out uint o;
void main() {
    uvec2 p = uvec2(gl_FragCoord.xy);
    o = (p.x + 64u * p.y) * 3u + k - 6u + uint(uv.x < -1.0);
}
