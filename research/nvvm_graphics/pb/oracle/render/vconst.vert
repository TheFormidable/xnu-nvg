#version 450
layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11; };
// pb43: a constant array indexed by the vertex index (caps_quad_vertex's corner[vid % 6])
layout(location = 0) out vec4 col;
void main() {
    const vec2 corner[6] = vec2[6](vec2(0, 0), vec2(1, 0), vec2(1, 1), vec2(0, 0), vec2(1, 1), vec2(0, 1));
    vec2 c = corner[gl_VertexIndex % 6];
    col = vec4(c, 0.0, 1.0);
    gl_Position = vec4(c * 2.0 - 1.0, 0.5, 1.0);
}
