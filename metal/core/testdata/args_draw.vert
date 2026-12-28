// SPDX-License-Identifier: GPL-3.0-only
// Host test of nvg_args indirect draws (test_args.c): a triangle that covers the target, its colour from the instance
// index (so baseInstance of the indirect arguments is checked) and the vertex index (so the index buffer is).
// glslangValidator -V --target-env vulkan1.2 --vn args_draw_vert_spv -o args_draw_vert_spv.h args_draw.vert
#version 460
layout(location = 0) flat out uint v_id;
void main() {
    uint k = uint(gl_VertexIndex) % 3u;
    vec2 p = k == 0u ? vec2(-1.0, -1.0) : k == 1u ? vec2(3.0, -1.0) : vec2(-1.0, 3.0);
    gl_Position = vec4(p, 0.0, 1.0);
    v_id = uint(gl_InstanceIndex) | (uint(gl_VertexIndex) << 8);
}
