#version 450
// pb21: g.vert's fullscreen triangle computed another way (same outputs): does the vertex key follow the shader?
void main() {
    int i = gl_VertexIndex;
    gl_Position = vec4(i == 1 ? 3.0 : -1.0, i == 2 ? 3.0 : -1.0, 0.0, 1.0);
}
