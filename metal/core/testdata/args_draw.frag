// SPDX-License-Identifier: GPL-3.0-only
// glslangValidator -V --target-env vulkan1.2 --vn args_draw_frag_spv -o args_draw_frag_spv.h args_draw.frag
#version 460
layout(location = 0) flat in uint v_id;
layout(location = 0) out uvec4 o;
void main() { o = uvec4(v_id & 0xffu, v_id >> 8, 7u, 1u); }
