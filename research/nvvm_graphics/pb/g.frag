#version 450
// P11 (pb11): each pixel of a 64x64 R32_UINT target gets (x + 64*y)*3 + 1
layout(location = 0) out uint o;
void main() {
    uvec2 p = uvec2(gl_FragCoord.xy);
    o = (p.x + 64u * p.y) * 3u + 1u;
}
