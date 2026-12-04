#version 450
layout(triangles) in;
layout(triangle_strip, max_vertices = 3) out;
layout(location = 0) in vec3 ic[];
layout(location = 0) out vec3 oc;
void main() {
    for (int i = 0; i < 3; ++i) { gl_Position = gl_in[i].gl_Position; oc = ic[i]; gl_Layer = gl_PrimitiveIDIn & 1; EmitVertex(); }
    EndPrimitive();
}
