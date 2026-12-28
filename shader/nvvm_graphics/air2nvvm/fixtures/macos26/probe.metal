// SPDX-License-Identifier: GPL-3.0-only
// Signatures of macOS 26's AIR (air.version 2.8) that differ from earlier ones: distinct numbers so that each argument
// of the intrinsics can be told apart. Compile: xcrun --sdk macosx metal -std=metal3.1 -c probe.metal, then llvm-dis.
#include <metal_stdlib>
using namespace metal;

kernel void p_simd(device const float *A [[buffer(0)]], device float *C [[buffer(1)]], constant ulong *k [[buffer(2)]],
                   device const half *Ah [[buffer(3)]], device half *Ch [[buffer(4)]]) {
    simdgroup_float8x8 a;
    simdgroup_load(a, A, 16, ulong2(2, 3), false); simdgroup_store(a, C, 24, ulong2(4, 5), false);
    simdgroup_load(a, A, 32, ulong2(6, 7), true);  simdgroup_store(a, C, 40, ulong2(9, 11), true);
    simdgroup_load(a, A, k[0], ulong2(k[1], k[2]), k[3] != 0); simdgroup_store(a, C, k[4], ulong2(k[5], k[6]), k[7] != 0);
    threadgroup float tg[256];
    simdgroup_store(a, tg, 12, ulong2(1, 0)); simdgroup_load(a, tg, 12, ulong2(0, 1)); simdgroup_store(a, C);
    simdgroup_half8x8 h; simdgroup_load(h, Ah); simdgroup_store(h, Ch);
}

kernel void p_tex(texture1d<uint, access::read_write> a [[texture(0)]], texture1d_array<uint, access::read_write> aa [[texture(1)]],
                  texture2d<uint, access::read_write> b [[texture(2)]], texture2d_array<uint, access::read_write> ba [[texture(3)]],
                  texture3d<uint, access::read_write> c [[texture(4)]], texture_buffer<uint, access::read_write> u [[texture(5)]],
                  device uint *o [[buffer(0)]], uint3 g [[thread_position_in_grid]]) {
    uint4 e = 9u;
#define OPS(T, ...) \
    o[0] += T.atomic_fetch_add(__VA_ARGS__, 1u).x; o[1] += T.atomic_load(__VA_ARGS__).x; \
    T.atomic_store(__VA_ARGS__, uint4(3u)); o[2] += T.atomic_exchange(__VA_ARGS__, 5u).x; \
    o[3] += T.atomic_compare_exchange_weak(__VA_ARGS__, &e, 11u) ? 1 : 0;
    OPS(a, g.x)
    OPS(aa, g.x, g.y)
    OPS(b, g.xy)
    OPS(ba, g.xy, g.z)
    OPS(c, g)
    OPS(u, g.x)
}
