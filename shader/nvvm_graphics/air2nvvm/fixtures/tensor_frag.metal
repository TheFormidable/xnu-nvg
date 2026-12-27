/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal, Metal 4 tensors (docs/METAL4.md): matmul2d in a fragment function, over thread memory. Our own MSL; its AIR beside it, from
 *   xcrun metal -std=metal4.0 -target air64-apple-macos26.0 -c, then llvm-dis (LLVM 20) */
#include <metal_stdlib>
#include <metal_tensor>
#include <MetalPerformancePrimitives/MetalPerformancePrimitives.h>
using namespace metal;
using namespace mpp::tensor_ops;

typedef tensor<thread float, dextents<int, 2>, tensor_inline> pf;
typedef tensor<device float, dextents<int, 2>> tf;

fragment float4 tensor_frag_matmul(float4 pos [[position]], tf weights [[buffer(0)]]) {
    float in[4] = { pos.x, pos.y, 1.0f, 0.0f }, out[4];
    pf x(in, dextents<int, 2>(4, 1)), y(out, dextents<int, 2>(4, 1));
    constexpr auto d = matmul2d_descriptor(4, 1, 4);
    matmul2d<d, execution_thread> op;
    op.run(weights, x, y);
    return float4(out[0], out[1], out[2], out[3]);
}
