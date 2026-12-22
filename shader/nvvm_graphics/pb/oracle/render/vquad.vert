#version 450
layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11; };
// pb43: caps_quad_vertex in GLSL: instance index, a constant array by vertex index, a flat colour, the block test
layout(location = 0) flat out vec4 col;
void main() {
    const vec2 corner[6] = vec2[6](vec2(0, 0), vec2(1, 0), vec2(1, 1), vec2(0, 0), vec2(1, 1), vec2(0, 1));
    vec2 c = corner[gl_VertexIndex % 6];
    float x0 = -1.0, x1 = 1.0;
    vec4 color = vec4(1.0);
    if (gl_InstanceIndex == 1) { x1 = 0.0; color = vec4(1, 0, 0, 1); }
    else if (gl_InstanceIndex == 2) { x0 = 0.0; color = vec4(0, 1, 0, 1); }
    else if (gl_InstanceIndex == 3) { color = vec4(0, 0, 1, 1); }
    if (uint(gl_VertexIndex) / 6u != r0) color = vec4(1, 0, 1, 1);
    col = color;
    gl_Position = vec4(mix(x0, x1, c.x), c.y * 2.0 - 1.0, 0.5, 1.0);
}
