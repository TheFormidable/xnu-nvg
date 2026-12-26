// SPDX-License-Identifier: GPL-3.0-only
// Host test of nvg_render: a fragment function that samples [[texture(0)]] with [[sampler(0)]] (set 1, bindings 32 and
// 160 of the graphics layout) at the pixel's position over a 64x64 target.
#version 460
layout(set = 1, binding = 32) uniform texture2D tex0;
layout(set = 1, binding = 160) uniform sampler smp0;
layout(location = 0) in vec4 v_col;
layout(location = 0) out vec4 o;

void main() {
    o = texture(sampler2D(tex0, smp0), gl_FragCoord.xy / 64.0);
}
