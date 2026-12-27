// SPDX-License-Identifier: GPL-3.0-only
// Host test of nvg_render's tessellation (test_tess.c): the pass-through vertex stage of a patch list: one control point per invocation.
// Regenerate test_tess_spv.h: sh gen_tess_spv.sh
#version 460
layout(location = 0) in vec4 pos;
layout(location = 0) out vec4 cp;
void main() { cp = pos; gl_Position = pos; }
