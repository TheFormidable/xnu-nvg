/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal, Metal 4 tensors (docs/METAL4.md): tensor arguments, element access and extents. Our own MSL; its AIR beside it, from
 *   xcrun metal -std=metal4.0 -target air64-apple-macos26.0 -c, then llvm-dis (LLVM 20) */
#include <metal_stdlib>
#include <metal_tensor>
using namespace metal;

typedef tensor<device float, dextents<int, 2>> tf;
typedef tensor<device half, dextents<int, 2>> th;

kernel void tensor_args_float(tf a [[buffer(0)]], tf b [[buffer(1)]], device int *e [[buffer(2)]],
                              uint2 p [[thread_position_in_grid]]) {
    e[0] = a.get_extent(0);
    e[1] = a.get_extent(1);
    if (int(p.x) < b.get_extent(0) && int(p.y) < b.get_extent(1)) b[p.x, p.y] = a[p.x, p.y] * 2.0f;
}

kernel void tensor_args_half(th a [[buffer(0)]], th b [[buffer(1)]], uint2 p [[thread_position_in_grid]]) {
    b[p.x, p.y] = a[p.x, p.y] + half(1);
}
