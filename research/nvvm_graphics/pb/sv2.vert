#version 450
// pb32d (P17): the vertex stage of Graphite's text/path interface: a flat uint, a noperspective vec4, a vec2, two floats
layout(location = 0) flat out uint k;
layout(location = 1) noperspective out vec4 c;
layout(location = 2) out vec2 t;
layout(location = 3) out float a;
layout(location = 4) out float b;
void main() {
    vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
    k = uint(gl_VertexIndex); c = vec4(p, 0.0, 1.0); t = p; a = p.x; b = p.y;
}
