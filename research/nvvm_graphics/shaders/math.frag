#version 450
layout(location = 0) in vec4 a;
layout(location = 1) flat in ivec2 k;
layout(location = 2) noperspective in vec2 np;
layout(location = 3) centroid in vec2 ce;
layout(location = 0) out vec4 o;
void main() {
    vec4 r = sin(a) * cos(a.yzwx) + exp2(a) * inversesqrt(abs(a) + 1.0);
    r.x += float(bitCount(k.x) + findMSB(k.y));
    r.yz += fma(np, ce, vec2(0.5));
    o = clamp(r, 0.0, 1.0);
}
