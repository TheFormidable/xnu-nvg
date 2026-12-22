// accout (PB7): the shape in which MPSGraph's conv2D wrote zeros on the RTX 5050, written from scratch: per thread two
// float4 accumulators carried through an outer loop whose trip count comes from a buffer (0 skips it: the stores then
// read zero) and an inner loop of 8 over threadgroup memory with barriers; then 8 half stores, each behind its bound.
#include <metal_stdlib>
using namespace metal;
struct P { uint rounds; uint n; uint pad0, pad1; };
kernel void accout(device const half *in [[buffer(0)]], device const float4 *w [[buffer(1)]], device half *out [[buffer(2)]],
                   constant P &p [[buffer(3)]], threadgroup float *tg [[threadgroup(0)]],
                   uint l [[thread_position_in_threadgroup]], uint g [[threadgroup_position_in_grid]]) {
  float4 a0 = 0, a1 = 0;
  threadgroup float4 *tw = (threadgroup float4 *)(tg + 288);
  for (uint r = 0; r < p.rounds; r++) {
    tg[l] = float(in[(g * 128 + l + r) % p.n]);
    if (l < 64) tw[l] = w[(l + r) % 64];
    threadgroup_barrier(mem_flags::mem_threadgroup);
    for (uint k = 0; k < 8; k++) {
      float x0 = tg[((l >> 3) + k * 36) % 128], x1 = tg[((l >> 3) + 16 + k * 36) % 128];
      float4 v = tw[(l & 7) + k * 8 % 64];
      a0 += x0 * v; a1 += x1 * v;
    }
    threadgroup_barrier(mem_flags::mem_threadgroup);
  }
  uint o = (g * 128 + l) * 8;
  if (o + 0 < p.n * 4) out[o + 0] = half(a0.x);
  if (o + 1 < p.n * 4) out[o + 1] = half(a0.y);
  if (o + 2 < p.n * 4) out[o + 2] = half(a0.z);
  if (o + 3 < p.n * 4) out[o + 3] = half(a0.w);
  if (o + 4 < p.n * 4) out[o + 4] = half(a1.x);
  if (o + 5 < p.n * 4) out[o + 5] = half(a1.y);
  if (o + 6 < p.n * 4) out[o + 6] = half(a1.z);
  if (o + 7 < p.n * 4) out[o + 7] = half(a1.w);
}
