// SPDX-License-Identifier: GPL-3.0-only
#version 460
layout(location = 0) flat in vec4 col;
layout(location = 0) out vec4 o;
void main() { o = vec4(col.x, col.y, 0.0, 1.0); }
