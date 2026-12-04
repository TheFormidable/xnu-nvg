#version 450
// pb21: g.frag's interface (gl_FragCoord in, uint out at 0) with other arithmetic
layout(location = 0) out uint o;
void main() {
    uvec2 p = uvec2(gl_FragCoord.xy);
    o = (p.x + 64u * p.y) * 5u + 2u;
}
