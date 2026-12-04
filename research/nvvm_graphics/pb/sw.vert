#version 450
// pb32 (P17): the vertex stage of the pipeline-state sweep: four varyings, all written
layout(location = 0) out vec4 o0;
layout(location = 1) out vec4 o1;
layout(location = 2) out vec4 o2;
layout(location = 3) out vec4 o3;
void main() {
    vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
    o0 = vec4(p, 0.0, 1.0); o1 = o0 * 2.0; o2 = o0 * 3.0; o3 = o0 * 4.0;
}
