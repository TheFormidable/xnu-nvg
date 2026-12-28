// SPDX-License-Identifier: GPL-3.0-only
// M6: a kernel whose m_dyn_scale is in audit2-dylib (linked as a dynamic library at pipeline creation)
#include <metal_stdlib>
using namespace metal;
extern float m_dyn_scale(float x);
kernel void m_dyn(device float *o [[buffer(0)]], uint i [[thread_position_in_grid]]) { o[i] = m_dyn_scale(float(i)); }
