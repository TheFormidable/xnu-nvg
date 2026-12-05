#version 450
layout(push_constant) uniform R { uint r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11; };
// pb43: gl_InstanceIndex alone (caps_quad_vertex's [[instance_id]])
layout(location = 0) out vec4 col;
void main() {
    float x = float(gl_InstanceIndex) * 0.25;
    col = vec4(x);
    gl_Position = vec4(float(gl_VertexIndex & 1) + x, float(gl_VertexIndex >> 1), 0.5, 1.0);
}
