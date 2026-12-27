/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal, Metal 4 tensors (docs/METAL4.md): inline tensors over thread and threadgroup memory. Our own MSL; its AIR beside it, from
 *   xcrun metal -std=metal4.0 -target air64-apple-macos26.0 -c, then llvm-dis (LLVM 20) */
#include <metal_stdlib>
#include <metal_tensor>
using namespace metal;

typedef tensor<thread float, dextents<int, 2>, tensor_inline> pf;
typedef tensor<threadgroup half, dextents<int, 2>, tensor_inline> gh;

kernel void tensor_inline_thread(device float *o [[buffer(0)]], uint i [[thread_position_in_grid]]) {
    float m[16];
    for (int k = 0; k < 16; k++) m[k] = float(k + i);
    pf t(m, dextents<int, 2>(4, 4));
    o[i] = t[int(i & 3), 1] + float(t.get_extent(0));
}

kernel void tensor_inline_threadgroup(device half *o [[buffer(0)]], threadgroup half *g [[threadgroup(0)]],
                                      uint i [[thread_position_in_threadgroup]]) {
    gh t(g, dextents<int, 2>(8, 8));
    t[int(i & 7), int(i >> 3 & 7)] = half(i);
    threadgroup_barrier(mem_flags::mem_threadgroup);
    o[i] = t[int(i >> 3 & 7), int(i & 7)];
}
