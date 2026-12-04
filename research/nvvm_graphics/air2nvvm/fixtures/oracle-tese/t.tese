#version 450
layout(triangles, equal_spacing, ccw) in;
layout(location = 0) in vec4 cp[];
layout(location = 0) out vec4 color;
void main() {
  vec3 b = gl_TessCoord;
  gl_Position = cp[0] * b.x + cp[1] * b.y + cp[2] * b.z;
  color = vec4(b, float(gl_PrimitiveID));
}
