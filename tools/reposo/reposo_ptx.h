/* SPDX-License-Identifier: GPL-3.0-only: a multiply-add loop per thread, JIT compiled by NVIDIA's ptxas at load. */
static const char reposo_ptx[] =
    ".version 7.8\n.target sm_90\n.address_size 64\n"
    ".visible .entry spin(.param .u64 p, .param .u32 n)\n{\n"
    ".reg .u32 %r<4>;\n.reg .u64 %rd<4>;\n.reg .f32 %f<2>;\n.reg .pred %q<1>;\n"
    "ld.param.u64 %rd1, [p];\nld.param.u32 %r1, [n];\nmov.u32 %r2, %tid.x;\ncvt.rn.f32.u32 %f1, %r2;\nmov.u32 %r3, 0;\n"
    "LOOP:\nfma.rn.f32 %f1, %f1, 0f3F7FFFF0, 0f3F800000;\nadd.u32 %r3, %r3, 1;\nsetp.lt.u32 %q0, %r3, %r1;\n@%q0 bra LOOP;\n"
    "mul.wide.u32 %rd2, %r2, 4;\nadd.u64 %rd3, %rd1, %rd2;\nst.global.f32 [%rd3], %f1;\nret;\n}\n";
