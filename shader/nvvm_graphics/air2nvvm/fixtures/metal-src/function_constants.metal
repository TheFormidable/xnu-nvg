// SPDX-License-Identifier: GPL-3.0-only
// Regression input for AIR -> NVVM function-constant specialization.
#include <metal_stdlib>
using namespace metal;

constant uint4 fcVector [[function_constant(0)]];

kernel void vector_constant(device uint4 *out [[buffer(0)]],
                            uint id [[thread_position_in_grid]]) {
    out[id] = fcVector + uint4(id);
}
