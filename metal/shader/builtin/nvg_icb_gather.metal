// SPDX-License-Identifier: Apache-2.0
// NVGMetal (M12 phase 2): an execution of an indirect command buffer that kernels encode. One thread per (candidate,
// slot): the slot's record (metal/core/nvg_icb_gpu.h) becomes the indirect arguments of that candidate (a pipeline, a
// primitive type, indexed or not), all zero when the slot is not that candidate's. An indexed slot's indices are
// copied as 32-bit into its own block of `cap` indices (more than cap: the slot draws nothing).
// The Mac turns it into nvg_icb_gather.ll (gen_icb_gather.sh mac); the cloud into the C array (gen_icb_gather.sh).
#include <metal_stdlib>
using namespace metal;

struct Combo { ulong pso; uint prim; uint indexed; };
struct Desc { uint first, n, ncomb, cap; Combo c[1]; };

kernel void nvg_icb_gather(device const uchar *icb [[buffer(0)]], device uint *out [[buffer(1)]], device uint *idx [[buffer(2)]],
                           device const Desc &d [[buffer(3)]], uint t [[thread_position_in_grid]])
{
    if (t >= d.n * d.ncomb) return;
    const uint k = t / d.n, s = t % d.n, slot = d.first + s;
    device uint *o = out + 5 * t;
    o[0] = 0; o[1] = 0; o[2] = 0; o[3] = 0; o[4] = 0;
    device const uchar *r = icb + 64 + ulong(slot) * 640;
    const uint f = *(device const uint *)(r + 0);
    if (!(f & 1u)) return;
    if (*(device const ulong *)(r + 32) != d.c[k].pso) return;
    if (*(device const uint *)(r + 4) != d.c[k].prim) return;
    const bool ix = (f & 2u) != 0;
    if (ix != (d.c[k].indexed != 0)) return;
    device const uint *a = (device const uint *)(r + 8);
    if (!ix) { o[0] = a[0]; o[1] = a[1]; o[2] = a[2]; o[3] = a[3]; return; }
    const uint cnt = a[0];
    if (cnt > d.cap) return;
    const ulong ia = *(device const ulong *)(r + 40);
    device uint *dst = idx + ulong(s) * d.cap;
    if (f & 4u) { device const uint *src = reinterpret_cast<device const uint *>(ia); for (uint j = 0; j < cnt; j++) dst[j] = src[j]; }
    else { device const ushort *src = reinterpret_cast<device const ushort *>(ia); for (uint j = 0; j < cnt; j++) dst[j] = src[j]; }
    o[0] = cnt; o[1] = a[1]; o[2] = s * d.cap; o[3] = a[3]; o[4] = a[4];
}
