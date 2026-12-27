/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal, Metal 4 tensors (docs/METAL4.md): convolution2d (NHWC activations, HWIO weights). Our own MSL; its AIR beside it, from
 *   xcrun metal -std=metal4.0 -target air64-apple-macos26.0 -c, then llvm-dis (LLVM 20) */
#include <metal_stdlib>
#include <metal_tensor>
#include <MetalPerformancePrimitives/MetalPerformancePrimitives.h>
using namespace metal;
using namespace mpp::tensor_ops;

typedef tensor<device half, dextents<int, 4>> t4;

kernel void conv2d_thread(t4 a [[buffer(0)]], t4 w [[buffer(1)]], t4 o [[buffer(2)]]) {
    constexpr auto d = convolution2d_descriptor(int4(4, 8, 8, 1), int4(3, 10, 10, 1), int2(3, 3),
        convolution2d_activation_layout::nhwc, convolution2d_weights_layout::hwio);
    convolution2d<d, execution_thread> op;
    op.run(a, w, o);
}

kernel void conv2d_simdgroup(t4 a [[buffer(0)]], t4 w [[buffer(1)]], t4 o [[buffer(2)]]) {
    constexpr auto d = convolution2d_descriptor(int4(4, 8, 8, 1), int4(3, 10, 10, 1), int2(3, 3),
        convolution2d_activation_layout::nhwc, convolution2d_weights_layout::hwio);
    convolution2d<d, execution_simdgroup> op;
    op.run(a, w, o);
}

kernel void conv2d_simdgroups4(t4 a [[buffer(0)]], t4 w [[buffer(1)]], t4 o [[buffer(2)]]) {
    constexpr auto d = convolution2d_descriptor(int4(4, 8, 8, 1), int4(3, 10, 10, 1), int2(3, 3),
        convolution2d_activation_layout::nhwc, convolution2d_weights_layout::hwio);
    convolution2d<d, execution_simdgroups<4>> op;
    op.run(a, w, o);
}

kernel void conv2d_accumulate(t4 a [[buffer(0)]], t4 w [[buffer(1)]], t4 o [[buffer(2)]]) {
    constexpr auto d = convolution2d_descriptor(int4(4, 8, 8, 1), int4(3, 10, 10, 1), int2(3, 3),
        convolution2d_activation_layout::nhwc, convolution2d_weights_layout::hwio, int2(1, 1), int2(1, 1), 1, false, convolution2d_descriptor::mode::multiply_accumulate);
    convolution2d<d, execution_thread> op;
    op.run(a, w, o);
}
