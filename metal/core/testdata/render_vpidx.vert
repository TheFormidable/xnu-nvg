// SPDX-License-Identifier: GPL-3.0-only
// Host test of nvg_render (t_viewports): render_vert.vert's stand-in that also writes [[viewport_array_index]]
// (gl_ViewportIndex): the instance index picks the viewport. Regenerate test_render_spv.h: sh gen_render_spv.sh
#version 460
#extension GL_ARB_shader_viewport_layer_array : require
layout(location = 0) in vec4 pos;
layout(location = 1) in vec4 col;
layout(location = 0) out vec4 v_col;
void main() {
    gl_Position = vec4(pos.xy, pos.z, 1.0);
    gl_PointSize = 1.0;
    gl_ViewportIndex = gl_InstanceIndex;
    v_col = col;
}
