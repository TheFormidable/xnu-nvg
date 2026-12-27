/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal, Metal 4 tensors (docs/METAL4.md): matmul2d in every execution scope, transposes and accumulation. Our own MSL; its AIR beside it, from
 *   xcrun metal -std=metal4.0 -target air64-apple-macos26.0 -c, then llvm-dis (LLVM 20) */
#include <metal_stdlib>
#include <metal_tensor>
#include <MetalPerformancePrimitives/MetalPerformancePrimitives.h>
using namespace metal;
using namespace mpp::tensor_ops;

typedef tensor<device float, dextents<int, 2>> tf;
typedef tensor<device half, dextents<int, 2>> th;

kernel void mm_thread_float(tf a [[buffer(0)]], tf b [[buffer(1)]], tf c [[buffer(2)]]) {
    constexpr auto d = matmul2d_descriptor(8, 8, 8, false, false);
    matmul2d<d, execution_thread> op;
    op.run(a, b, c);
}

kernel void mm_simdgroup_float(tf a [[buffer(0)]], tf b [[buffer(1)]], tf c [[buffer(2)]]) {
    constexpr auto d = matmul2d_descriptor(8, 8, 8, false, false);
    matmul2d<d, execution_simdgroup> op;
    op.run(a, b, c);
}

kernel void mm_simdgroups4_float(tf a [[buffer(0)]], tf b [[buffer(1)]], tf c [[buffer(2)]]) {
    constexpr auto d = matmul2d_descriptor(8, 8, 8, false, false);
    matmul2d<d, execution_simdgroups<4>> op;
    op.run(a, b, c);
}

kernel void mm_thread_half(th a [[buffer(0)]], th b [[buffer(1)]], th c [[buffer(2)]]) {
    constexpr auto d = matmul2d_descriptor(8, 8, 8, false, false);
    matmul2d<d, execution_thread> op;
    op.run(a, b, c);
}

kernel void mm_simdgroup_half(th a [[buffer(0)]], th b [[buffer(1)]], th c [[buffer(2)]]) {
    constexpr auto d = matmul2d_descriptor(8, 8, 8, false, false);
    matmul2d<d, execution_simdgroup> op;
    op.run(a, b, c);
}

kernel void mm_simdgroups4_half(th a [[buffer(0)]], th b [[buffer(1)]], th c [[buffer(2)]]) {
    constexpr auto d = matmul2d_descriptor(8, 8, 8, false, false);
    matmul2d<d, execution_simdgroups<4>> op;
    op.run(a, b, c);
}

kernel void mm_tn_float(tf a [[buffer(0)]], tf b [[buffer(1)]], tf c [[buffer(2)]]) {
    constexpr auto d = matmul2d_descriptor(8, 8, 8, true, false);
    matmul2d<d, execution_thread> op;
    op.run(a, b, c);
}

kernel void mm_nt_float(tf a [[buffer(0)]], tf b [[buffer(1)]], tf c [[buffer(2)]]) {
    constexpr auto d = matmul2d_descriptor(8, 8, 8, false, true);
    matmul2d<d, execution_thread> op;
    op.run(a, b, c);
}

kernel void mm_tt_float(tf a [[buffer(0)]], tf b [[buffer(1)]], tf c [[buffer(2)]]) {
    constexpr auto d = matmul2d_descriptor(8, 8, 8, true, true);
    matmul2d<d, execution_thread> op;
    op.run(a, b, c);
}

kernel void mm_dynamic_k_float(tf a [[buffer(0)]], tf b [[buffer(1)]], tf c [[buffer(2)]]) {
    constexpr auto d = matmul2d_descriptor(8, 8, int(metal::dynamic_extent), false, false);
    matmul2d<d, execution_thread> op;
    op.run(a, b, c);
}

kernel void mm_accumulate_float(tf a [[buffer(0)]], tf b [[buffer(1)]], tf c [[buffer(2)]]) {
    constexpr auto d = matmul2d_descriptor(8, 8, 8, false, false, false, matmul2d_descriptor::mode::multiply_accumulate);
    matmul2d<d, execution_thread> op;
    op.run(a, b, c);
}
