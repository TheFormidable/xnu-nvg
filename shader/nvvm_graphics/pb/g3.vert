#version 450
// pb22: g.vert's fullscreen triangle with two varyings (location 0 vec2 smooth, location 1 uint flat)
layout(location = 0) out vec2 uv;
layout(location = 1) flat out uint k;
void main() {
    vec2 p = vec2(float((gl_VertexIndex << 1) & 2), float(gl_VertexIndex & 2));
    uv = p;
    k = 7u;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
