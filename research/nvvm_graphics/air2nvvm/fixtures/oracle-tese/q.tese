#version 450
layout(quads, fractional_odd_spacing, cw) in;
layout(location = 0) in vec4 cp[];
layout(location = 0) out vec4 color;
void main() {
  vec2 uv = gl_TessCoord.xy;
  gl_Position = mix(mix(cp[0], cp[1], uv.x), mix(cp[3], cp[2], uv.x), uv.y);
  color = vec4(uv, gl_TessLevelOuter[0], gl_TessLevelInner[0]);
}
