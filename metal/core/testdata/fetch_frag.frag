// SPDX-License-Identifier: GPL-3.0-only
// Host test of nvg_render's framebuffer fetch (test_fetch.c): what air2nvvm makes of a fragment function that reads
// [[color(0)]]: a texel load of the attachment's copy at the pixel's position (layer 0), here at fragment texture slot 3
// (binding 32 + 3 of set 1). The output is half of what the attachment held.
// Regenerate test_fetch_spv.h: sh gen_fetch_spv.sh
#version 460
#extension GL_EXT_samplerless_texture_functions : require
layout(set = 1, binding = 35) uniform texture2DArray fb0;
layout(location = 0) in vec4 v_col;
layout(location = 0) out vec4 o;

void main() {
    vec4 c = texelFetch(fb0, ivec3(ivec2(gl_FragCoord.xy), 0), 0);
    o = vec4(c.rgb * 0.5, 1.0);
}
