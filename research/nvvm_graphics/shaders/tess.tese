#version 450
layout(triangles, equal_spacing, ccw) in;
layout(location = 0) in vec3 ic[];
layout(location = 0) out vec3 oc;
void main() {
    gl_Position = gl_TessCoord.x * gl_in[0].gl_Position + gl_TessCoord.y * gl_in[1].gl_Position + gl_TessCoord.z * gl_in[2].gl_Position;
    oc = gl_TessCoord.x * ic[0] + gl_TessCoord.y * ic[1] + gl_TessCoord.z * ic[2];
}
