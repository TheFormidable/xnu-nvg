// SPDX-License-Identifier: GPL-3.0-only
// M6: a dynamic library (MTLLibraryTypeDynamic) and a kernel that calls into it (audit2-user.metal)
#include <metal_stdlib>
using namespace metal;
float m_dyn_scale(float x) { return 3.0f * x + 0.5f; }
