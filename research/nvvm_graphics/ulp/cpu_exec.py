#!/usr/bin/env python3
"""Turn air2nvvm's NVVM output for a ULP probe kernel into an x86-64 object that runs on the CPU, so the error of
the formulas air2nvvm writes can be measured apart from the hardware. Only the ABI glue is replaced:

  - nv.glv.accesschain(table|push, ..., i) / nv.glv.load_*  -> the address of host buffer i (table) or 0 (push base)
  - llvm.nvvm.read.sreg.i32(38..40) -> the thread index (cpu_tid), workgroup size 1, workgroup id 0; 12 (the lane)
    -> cpu_tid & 31
  - llvm.nvvm.vote(3, p) (ballot) -> every lane when p (the caller runs the 32 lanes one after the other);
    llvm.nvvm.membar, llvm.nvvm.barrier0 -> nothing (one thread at a time: a caller that needs a barrier runs the
    threads twice)
  - nv.glv.adjust_*                   -> identity
  - llvm.nvvm.cvt.f16.f32(mode, x)    -> fptrunc (round to nearest even, what mode 4 does on the GPU)
  - llvm.nvvm.{sin,cos}.approx.f32    -> llvm.{sin,cos} (only in vertex code; the probe is compute)
  - llvm.nvvm.{rcp,rsqrt,ex2,lg2}.approx.ftz.f32 (metal_math's MUFU hooks) -> the exact operation, subnormal input
    and output flushed; mathlib/test_math.c is where those hooks are checked with errors of several ulp

Fast-math flags are dropped (the x86 backend would otherwise use rsqrtss or split llvm.fma). Every math operation
keeps its LLVM meaning and is executed with IEEE-754 single/half arithmetic (correctly rounded
+ - * / sqrt fma) and glibc's sinf/expf/log2f... (< 1 ulp). The result is therefore the error of the expansion alone;
the error NVIDIA's lowering (MUFU, approximate division...) adds on top is what the GPU probe measures.
This is an analysis harness, it never stands in for the GPU.

usage: cpu_exec.py <in.bc> <entry symbol> <out.o>
"""
import re, subprocess, sys

STUBS = {
    'accesschain': lambda ret, args: (f'  %i = ptrtoint ptr addrspace(4) %a0 to i64\n'
                                      f'  %k = zext i32 %a{len(args) - 1} to i64\n'
                                      f'  %t = mul i64 %i, 0\n  %s = add i64 %t, %k\n'
                                      f'  %r = inttoptr i64 %s to ptr addrspace(4)\n  ret ptr addrspace(4) %r'),
}


APPROX = {
    'llvm.nvvm.rcp.approx.ftz.f32': '  %y = fdiv float 1.0, %x\n',
    'llvm.nvvm.rsqrt.approx.ftz.f32': '  %q = call float @llvm.sqrt.f32(float %x)\n  %y = fdiv float 1.0, %q\n',
    'llvm.nvvm.ex2.approx.ftz.f32': '  %y = call float @llvm.exp2.f32(float %x)\n',
    'llvm.nvvm.lg2.approx.ftz.f32': '  %y = call float @llvm.log2.f32(float %x)\n',
}


def main():
    src, entry, obj = sys.argv[1:4]
    ll = subprocess.run(['llvm-dis-18', src, '-o', '-'], check=True, capture_output=True, text=True).stdout
    out = []
    table_chain, push_chain = set(), set()
    for line in ll.splitlines():
        m = re.match(r'declare (.+?) @(nv\.glv\.[\w.]+|llvm\.nvvm\.[\w.]+)\((.*)\)', line)
        if not m:
            out.append(line)
            continue
        ret, name, args = m.groups()
        args = [a.strip() for a in re.split(r',(?![^{]*})', args)] if args else []
        params = ', '.join(f'{a} %a{i}' for i, a in enumerate(args))
        if name.startswith('nv.glv.accesschain._p3_'):
            # threadgroup memory: a GEP into the variable over the trailing indices
            idx = ', '.join(f'{a} %a{i}' for i, a in enumerate(args) if i > 1)
            body = f'  %r = getelementptr {args[1]}, ptr addrspace(3) %a0, {idx}\n  ret ptr addrspace(3) %r'
        elif re.match(r'nv\.glv\.load_\w+_p3_i$', name):
            body = f'  %v = load {ret}, ptr addrspace(3) %a0\n  ret {ret} %v'
        elif re.match(r'nv\.glv\.store_p3_\w+$', name):
            body = f'  store {args[1]} %a1, ptr addrspace(3) %a0\n  ret void'
        elif name.startswith('nv.glv.accesschain.'):
            # the last i32 index selects the table slot (buffer index) or the push word
            body = (f'  %k = zext i32 %a{len(args) - 1} to i64\n'
                    + ('  %k2 = add i64 %k, 4096\n  %r = inttoptr i64 %k2 to ptr addrspace(4)\n' if 'Push' in name
                       else '  %r = inttoptr i64 %k to ptr addrspace(4)\n')
                    + '  ret ptr addrspace(4) %r')
        elif name.startswith('nv.glv.load_i64_p4'):
            body = ('  %k = ptrtoint ptr addrspace(4) %a0 to i64\n'
                    '  %p = getelementptr [31 x i64], ptr @cpu_buf, i64 0, i64 %k\n'
                    '  %v = load i64, ptr %p\n  ret i64 %v')
        elif name.startswith('nv.glv.load_i_p4'):
            body = '  ret i32 0'
        elif name.startswith('nv.glv.adjust_'):
            body = f'  ret {ret} %a0'
        elif name == 'llvm.nvvm.read.sreg.i32':
            name = 'cpu.sreg'
            body = ('  %t = load i32, ptr @cpu_tid\n'
                    '  %x = icmp eq i32 %a0, 38\n  %w = icmp ult i32 %a0, 44\n'
                    '  %d = select i1 %w, i32 1, i32 0\n  %r0 = select i1 %x, i32 %t, i32 %d\n'
                    '  %l = icmp eq i32 %a0, 12\n  %tl = and i32 %t, 31\n  %r = select i1 %l, i32 %tl, i32 %r0\n  ret i32 %r')
        elif name == 'llvm.nvvm.vote':
            name = 'cpu.vote'
            body = ('  %m = select i1 %a1, i32 -1, i32 0\n  %s = insertvalue {i32, i1} undef, i32 %m, 0\n'
                    '  %r = insertvalue {i32, i1} %s, i1 %a1, 1\n  ret {i32, i1} %r')
        elif name in ('llvm.nvvm.membar', 'llvm.nvvm.barrier0'):
            name = 'cpu.' + name.split('.')[2]
            body = '  ret void'
        elif name == 'llvm.nvvm.cvt.f16.f32':
            name = 'cpu.cvt.f16.f32'
            body = '  %r = fptrunc float %a1 to half\n  ret half %r'
        elif name in ('llvm.nvvm.sin.approx.f32', 'llvm.nvvm.cos.approx.f32'):
            fn = name.split('.')[2]
            name = f'cpu.{fn}.approx'
            body = f'  %r = call float @llvm.{fn}.f32(float %a0)\n  ret float %r'
        elif name in APPROX:
            fn = name.split('.')[2]
            body = ('  %ia = bitcast float %a0 to i32\n  %ab = and i32 %ia, 2139095040\n  %iz = icmp eq i32 %ab, 0\n'
                    '  %sz = and i32 %ia, -2147483648\n  %zf = bitcast i32 %sz to float\n'
                    '  %x = select i1 %iz, float %zf, float %a0\n' + APPROX[name] +
                    '  %ib = bitcast float %y to i32\n  %bb = and i32 %ib, 2139095040\n  %oz = icmp eq i32 %bb, 0\n'
                    '  %so = and i32 %ib, -2147483648\n  %zo = bitcast i32 %so to float\n'
                    '  %r = select i1 %oz, float %zo, float %y\n  ret float %r')
            name = f'cpu.{fn}.approx'
        else:
            sys.exit(f'cpu_exec: no CPU stand-in for {name}')
        out.append(f'define internal {ret} @{name}({params}) alwaysinline {{\n{body}\n}}')
    text = '\n'.join(out)
    # fast-math flags would let the x86 backend substitute its own approximations (rsqrtss, mul+add for llvm.fma):
    # the CPU run executes the formula exactly as written, so they go
    text = re.sub(r'\b(fast|reassoc|nnan|ninf|nsz|arcp|contract|afn) (?=(float|half|<|fadd|fsub|fmul|fdiv|frem|fneg|call|fcmp|select|nnan|ninf|nsz|arcp|contract|afn|reassoc|fast))', '', text)
    text = re.sub(r'\b(fast|reassoc|nnan|ninf|nsz|arcp|contract|afn) (?=(float|half|<|fadd|fsub|fmul|fdiv|frem|fneg|call|fcmp|select|nnan|ninf|nsz|arcp|contract|afn|reassoc|fast))', '', text)
    text = text.replace('@llvm.nvvm.read.sreg.i32', '@cpu.sreg').replace('@llvm.nvvm.vote(', '@cpu.vote(').replace('@llvm.nvvm.membar(', '@cpu.membar(').replace('@llvm.nvvm.barrier0(', '@cpu.barrier0(').replace('@llvm.nvvm.cvt.f16.f32', '@cpu.cvt.f16.f32')
    text = text.replace('@llvm.nvvm.sin.approx.f32', '@cpu.sin.approx').replace('@llvm.nvvm.cos.approx.f32', '@cpu.cos.approx')
    for n in APPROX:
        text = text.replace('@' + n + '(', '@cpu.' + n.split('.')[2] + '.approx(')
    for f in ('sqrt', 'exp2', 'log2'):
        if f'@llvm.{f}.f32(' in text and f'declare float @llvm.{f}.f32' not in text:
            text += f'declare float @llvm.{f}.f32(float)\n'
    text = re.sub(r'@main_\d+\b', f'@{entry}', text)
    text = text.replace('target triple = "nvsass-nvidia-spirv"', '')
    text = re.sub(r'^target (datalayout|triple) = .*$', '', text, flags=re.M)
    text += '\n@cpu_buf = external global [31 x i64]\n@cpu_tid = external global i32\n'
    if 'declare float @llvm.sin.f32' not in text and '@cpu.sin.approx' in text:
        text += 'declare float @llvm.sin.f32(float)\n'
    if 'declare float @llvm.cos.f32' not in text and '@cpu.cos.approx' in text:
        text += 'declare float @llvm.cos.f32(float)\n'
    # x86-64 has no FMA in the baseline ISA: llvm.fmuladd stays mul+add, llvm.fma calls glibc's correctly rounded fmaf
    r = subprocess.run(['clang-18', '-x', 'ir', '-', '-c', '-O1', '-fPIC', '-o', obj,
                        '-Wno-override-module', '-target', 'x86_64-linux-gnu'], input=text, text=True, capture_output=True)
    if r.returncode:
        open(obj + '.ll', 'w').write(text)
        sys.exit(f'cpu_exec: clang failed for {src}:\n{r.stderr[:2000]}')


if __name__ == '__main__':
    main()
