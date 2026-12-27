/* SPDX-License-Identifier: GPL-3.0-only */
/* NVGMetal, Metal 4 tensors (docs/METAL4.md): one inline tensor per element type, to read the i8 type code of
 * air.init_strided_private_tensor. Our own MSL; its AIR beside it, from
 *   xcrun metal -std=metal4.0 -target air64-apple-macos26.0 -c, then llvm-dis (LLVM 20) */
#include <metal_stdlib>
#include <metal_tensor>
using namespace metal;

kernel void ty_half(device half *o [[buffer(0)]], device const half *in [[buffer(1)]], uint i [[thread_position_in_grid]]) {
    half m[4] = { in[0], in[1], in[2], in[3] };
    tensor<thread half, dextents<int, 1>, tensor_inline> t(m, dextents<int, 1>(4));
    o[i] = t[int(i & 3)];
}

kernel void ty_bfloat(device bfloat *o [[buffer(0)]], device const bfloat *in [[buffer(1)]], uint i [[thread_position_in_grid]]) {
    bfloat m[4] = { in[0], in[1], in[2], in[3] };
    tensor<thread bfloat, dextents<int, 1>, tensor_inline> t(m, dextents<int, 1>(4));
    o[i] = t[int(i & 3)];
}

kernel void ty_float(device float *o [[buffer(0)]], device const float *in [[buffer(1)]], uint i [[thread_position_in_grid]]) {
    float m[4] = { in[0], in[1], in[2], in[3] };
    tensor<thread float, dextents<int, 1>, tensor_inline> t(m, dextents<int, 1>(4));
    o[i] = t[int(i & 3)];
}

kernel void ty_int8(device signed char *o [[buffer(0)]], device const signed char *in [[buffer(1)]], uint i [[thread_position_in_grid]]) {
    signed char m[4] = { in[0], in[1], in[2], in[3] };
    tensor<thread signed char, dextents<int, 1>, tensor_inline> t(m, dextents<int, 1>(4));
    o[i] = t[int(i & 3)];
}

kernel void ty_uint8(device uchar *o [[buffer(0)]], device const uchar *in [[buffer(1)]], uint i [[thread_position_in_grid]]) {
    uchar m[4] = { in[0], in[1], in[2], in[3] };
    tensor<thread uchar, dextents<int, 1>, tensor_inline> t(m, dextents<int, 1>(4));
    o[i] = t[int(i & 3)];
}

kernel void ty_int16(device short *o [[buffer(0)]], device const short *in [[buffer(1)]], uint i [[thread_position_in_grid]]) {
    short m[4] = { in[0], in[1], in[2], in[3] };
    tensor<thread short, dextents<int, 1>, tensor_inline> t(m, dextents<int, 1>(4));
    o[i] = t[int(i & 3)];
}

kernel void ty_uint16(device ushort *o [[buffer(0)]], device const ushort *in [[buffer(1)]], uint i [[thread_position_in_grid]]) {
    ushort m[4] = { in[0], in[1], in[2], in[3] };
    tensor<thread ushort, dextents<int, 1>, tensor_inline> t(m, dextents<int, 1>(4));
    o[i] = t[int(i & 3)];
}

kernel void ty_int32(device int *o [[buffer(0)]], device const int *in [[buffer(1)]], uint i [[thread_position_in_grid]]) {
    int m[4] = { in[0], in[1], in[2], in[3] };
    tensor<thread int, dextents<int, 1>, tensor_inline> t(m, dextents<int, 1>(4));
    o[i] = t[int(i & 3)];
}

kernel void ty_uint32(device uint *o [[buffer(0)]], device const uint *in [[buffer(1)]], uint i [[thread_position_in_grid]]) {
    uint m[4] = { in[0], in[1], in[2], in[3] };
    tensor<thread uint, dextents<int, 1>, tensor_inline> t(m, dextents<int, 1>(4));
    o[i] = t[int(i & 3)];
}

kernel void ty_float_threadgroup(device float *o [[buffer(0)]], threadgroup float *g [[threadgroup(0)]],
                                 uint i [[thread_position_in_threadgroup]]) {
    tensor<threadgroup float, dextents<int, 1>, tensor_inline> t(g, dextents<int, 1>(64));
    o[i] = t[int(i & 63)];
}
