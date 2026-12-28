// SPDX-License-Identifier: GPL-3.0-only
// NVGMetal (M12 phase 2): an execution of an indirect command buffer that kernels encode. One thread per (candidate,
// slot): the slot's record (metal/core/nvg_icb_gpu.h) becomes the indirect arguments of that candidate (a pipeline, a
// primitive type, indexed or not), all zero when the slot is not that candidate's. An indexed slot's indices are
// copied as 32-bit into its own block of `cap` indices (more than cap: the slot draws nothing). With pertables, the
// threads of candidate 0 also write each slot's vertex and fragment address tables (the encoder's, with the buffers the
// command set): buffer 4, the vertex table of slot s at s * tstride, the fragment one at (n + s) * tstride. With
// range != 0, only the slots inside the range the GPU wrote there run.
// The Mac turns it into nvg_icb_gather.ll (gen_icb_gather.sh mac); the cloud into the C array (gen_icb_gather.sh).
#include <metal_stdlib>
using namespace metal;

struct Combo { ulong pso; uint prim; uint indexed; };
struct Desc { uint first, n, ncomb, cap, tstride, pertables; ulong range; ulong vtab[32], ftab[32]; Combo c[1]; };

kernel void nvg_icb_gather(device const uchar *icb [[buffer(0)]], device uint *out [[buffer(1)]], device uint *idx [[buffer(2)]],
                           device const Desc &d [[buffer(3)]], device uchar *tables [[buffer(4)]], uint t [[thread_position_in_grid]])
{
    if (t >= d.n * d.ncomb) return;
    const uint k = t / d.n, s = t % d.n, slot = d.first + s;
    device uint *o = out + 5 * t;
    o[0] = 0; o[1] = 0; o[2] = 0; o[3] = 0; o[4] = 0;
    device const uchar *r = icb + 64 + ulong(slot) * 640;
    if (d.pertables && k == 0) {
        device ulong *vt = (device ulong *)(tables + ulong(s) * d.tstride), *ft = (device ulong *)(tables + ulong(d.n + s) * d.tstride);
        const uint vs = *(device const uint *)(r + 624), fsb = *(device const uint *)(r + 628);
        device const ulong *vb = (device const ulong *)(r + 128), *fb = (device const ulong *)(r + 376);
        for (uint j = 0; j < 32; j++) {
            vt[j] = j < 31 && ((vs >> j) & 1u) ? vb[j] : d.vtab[j];
            ft[j] = j < 31 && ((fsb >> j) & 1u) ? fb[j] : d.ftab[j];
        }
    }
    if (d.range) {   /* executeCommandsInBuffer:indirectBuffer: only the slots inside the {location, length} the GPU wrote */
        device const uint *rg = reinterpret_cast<device const uint *>(d.range);
        if (slot < rg[0] || slot - rg[0] >= rg[1]) return;
    }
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

// The same for a compute ICB: one thread per (candidate, slot), a candidate being a kernel (its gpuResourceID, 0: the
// encoder's) with a threadgroup size and threadgroup memory lengths, the shape Vulkan fixes when a dispatch is recorded.
// A slot gives its candidate the threadgroups to dispatch (Vulkan's VkDispatchIndirectCommand), zero otherwise; a
// command's threadgroup memory length 0 means the encoder's (etglen). With range != 0, only the slots inside the range
// the GPU wrote there ({location, length}, executeCommandsInBuffer:indirectBuffer:) run. With pertables, the threads
// of candidate 0 write each slot's kernel address table (the encoder's, with the buffers the command set) at s * tstride.
struct CCombo { ulong pso; uint tg[3]; uint tglen[8]; uint pad; };
struct CDesc { uint first, n, ncomb, tstride, pertables, pad; ulong range; uint etglen[8]; ulong ktab[32]; CCombo c[1]; };

kernel void nvg_icb_gather_compute(device const uchar *icb [[buffer(0)]], device uint *out [[buffer(1)]], device const CDesc &d [[buffer(2)]],
                                   device uchar *tables [[buffer(3)]], uint t [[thread_position_in_grid]])
{
    if (t >= d.n * d.ncomb) return;
    const uint k = t / d.n, s = t % d.n, slot = d.first + s;
    device uint *o = out + 3 * t;
    o[0] = 0; o[1] = 0; o[2] = 0;
    device const uchar *r = icb + 64 + ulong(slot) * 640;
    if (d.pertables && k == 0) {
        device ulong *kt = (device ulong *)(tables + ulong(s) * d.tstride);
        const uint ks = *(device const uint *)(r + 624);
        device const ulong *kb = (device const ulong *)(r + 128);
        for (uint j = 0; j < 32; j++) kt[j] = j < 31 && ((ks >> j) & 1u) ? kb[j] : d.ktab[j];
    }
    if (d.range) {
        device const uint *rg = reinterpret_cast<device const uint *>(d.range);
        if (slot < rg[0] || slot - rg[0] >= rg[1]) return;
    }
    const uint f = *(device const uint *)(r + 0);
    if (!(f & 1u)) return;
    if (d.c[k].pso && *(device const ulong *)(r + 32) != d.c[k].pso) return;
    device const uint *tg = (device const uint *)(r + 64), *tl = (device const uint *)(r + 80);
    for (uint j = 0; j < 3; j++) if (tg[j] != d.c[k].tg[j]) return;
    for (uint j = 0; j < 8; j++) if ((tl[j] ? tl[j] : d.etglen[j]) != d.c[k].tglen[j]) return;
    device const uint *g = (device const uint *)(r + 48);
    if (f & 16u) for (uint j = 0; j < 3; j++) o[j] = (g[j] + tg[j] - 1) / tg[j];
    else { o[0] = g[0]; o[1] = g[1]; o[2] = g[2]; }
}
