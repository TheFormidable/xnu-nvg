// SPDX-License-Identifier: GPL-3.0-only
// The evaluation stage (Metal's vertex function): the patch's position by bilinear interpolation of its corners; the colour is flat, the
// tessellation coordinate of the triangle's first vertex, so a draw's distinct colours count its tessellation grid.
#version 460
layout(quads, equal_spacing, cw) in;
layout(location = 0) in vec4 cp[];
layout(location = 0) flat out vec4 col;
void main() {
    vec2 uv = gl_TessCoord.xy;
    gl_Position = mix(mix(cp[0], cp[1], uv.x), mix(cp[3], cp[2], uv.x), uv.y);
    col = vec4(uv, float(gl_PrimitiveID), 1.0);
}
