/* SPDX-License-Identifier: GPL-3.0-only */
/* The nvg_store kernel (out[i] = i ^ base) for the card that answers: the prebuilt sm_120 cubin on an RTX 50 (compute
 * capability 12.0, no JIT), and on every other series the driver serves (GTX 16 and RTX 20 to 40: 7.5 to 8.9) the same
 * kernel as PTX, which the driver compiles for the card when it loads it. A cubin loads only on its own architecture. */
#ifndef NVG_STORE_IMAGE_H
#define NVG_STORE_IMAGE_H
#include "cuda_sm120_cubin.h"
static const char k_nvg_store_ptx[] =
    ".version 7.0\n.target sm_70\n.address_size 64\n"
    ".visible .entry nvg_store(.param .u64 out, .param .u32 base)\n{\n"
    "  .reg .b32 %r<6>;\n  .reg .b64 %rd<5>;\n"
    "  ld.param.u64 %rd1, [out];\n  ld.param.u32 %r1, [base];\n"
    "  mov.u32 %r2, %tid.x;\n  mov.u32 %r3, %ctaid.x;\n  mov.u32 %r4, %ntid.x;\n"
    "  mad.lo.u32 %r5, %r3, %r4, %r2;\n"
    "  cvta.to.global.u64 %rd2, %rd1;\n  mul.wide.u32 %rd3, %r5, 4;\n  add.u64 %rd4, %rd2, %rd3;\n"
    "  xor.b32 %r5, %r5, %r1;\n  st.global.u32 [%rd4], %r5;\n  ret;\n}\n";
static inline const void *nvg_store_image(int cc_major, int cc_minor, const char **what)
{
    const int cubin = cc_major == 12 && cc_minor == 0;
    if (what) *what = cubin ? "sm_120 cubin" : "PTX, compiled by the driver";
    return cubin ? (const void *)k_sm120_cubin : (const void *)k_nvg_store_ptx;
}
#endif
