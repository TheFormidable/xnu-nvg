#!/usr/bin/env python3
"""One AIR module per Metal operation that air2nvvm lowers on its own (the math, conversion and integer functions of
the Metal Shading Language, float and half, i8 to i64), each in a fragment, a kernel and a vertex function, for
test_generaciones.sh: every card generation's compiler must take each one the RTX 50's takes.
usage: ws_ops.py <out dir> [llvm-as]   writes <out>/<stage>.<op>.{ll,air} and <out>/jobs (ws_pipelines run jobs)"""
import concurrent.futures as cf, os, subprocess, sys
D = sys.argv[1].rstrip('/') + '/'
AS = sys.argv[2] if len(sys.argv) > 2 else 'llvm-as'
os.makedirs(D, exist_ok=True)
PRE = '''target datalayout = "e-p:64:64:64-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v24:32:32-v32:32:32-v48:64:64-v64:64:64-v96:128:128-v128:128:128-v192:256:256-v256:256:256-v512:512:512-v1024:1024:1024-n8:16:32"
target triple = "air64_v28-apple-macosx26.0.0"
'''
MODS = '''!llvm.module.flags = !{!1}
!air.version = !{!10}
!air.language_version = !{!11}
!air.compile_options = !{!12, !13}
!1 = !{i32 1, !"wchar_size", i32 4}
!10 = !{i32 2, i32 8, i32 0}
!11 = !{!"Metal", i32 4, i32 0, i32 0}
!12 = !{!"air.compile.denorms_disable"}
!13 = !{!"air.compile.fast_math_enable"}
'''
UN = 'acos acosh asin asinh atan atanh ceil cos cosh cospi exp exp10 exp2 fabs floor fract log log10 log2 rint round rsqrt saturate sign sin sinh sinpi sqrt tan tanh tanpi trunc'.split()
BI = 'atan2 copysign fmax fmin fmod pow powr step'.split()
TR = 'clamp fma mix smoothstep fmax3 fmin3 fmedian3'.split()
S = {'float': 'f32', 'half': 'f16'}
ops = []   # (name, body that makes %r (float) from %x (float), declarations)
def wrap(T):
    return ('%a = fadd float %x, 0.0\n', '%r = fadd float %o, 0.0\n') if T == 'float' else \
           ('%a = fptrunc float %x to half\n', '%r = fpext half %o to float\n')
for T in ('float', 'half'):
    i, o = wrap(T)
    for fast in ('', 'fast_'):
        for g, n in ((UN, 1), (BI, 2), (TR, 3)):
            for f in g:
                nm = 'air.%s%s.%s' % (fast, f, S[T])
                ops.append((nm, i + '%%o = call %s @%s(%s)\n' % (T, nm, ', '.join(T + ' %a' for _ in range(n))) + o,
                            'declare %s @%s(%s)\n' % (T, nm, ', '.join([T] * n))))
    for sg in 'su':
        for it in ('i8', 'i16', 'i32', 'i64'):
            nm = 'air.convert.%s.%s.f.%s' % (sg, it, S[T])
            ops.append((nm, i + '%%q = call %s @%s(%s %%a)\n%%r = %sitofp %s %%q to float\n' % (it, nm, T, sg, it),
                        'declare %s @%s(%s)\n' % (it, nm, T)))
            nm = 'air.convert.f.%s.%s.%s' % (S[T], sg, it)
            q = 'add i32 %j, 1' if it == 'i32' else ('zext i32 %j to i64' if it == 'i64' else 'trunc i32 %%j to %s' % it)
            ops.append((nm, '%%j = fptoui float %%x to i32\n%%q = %s\n%%o = call %s @%s(%s %%q)\n' % (q, T, nm, it) + o,
                        'declare %s @%s(%s)\n' % (T, nm, it)))
    for op in ('fdiv', 'frem'):
        ops.append((op + '.' + S[T], i + '%%b = fadd %s %%a, 3.0\n%%o = %s %s %%a, %%b\n' % (T, op, T) + o, ''))
INT = (('clz', 1), ('ctz', 1), ('popcount', 1), ('reverse_bits', 1), ('rotate', 2), ('abs.s', 1), ('mul_hi.s', 2), ('mul_hi.u', 2),
       ('add_sat.s', 2), ('add_sat.u', 2), ('sub_sat.s', 2), ('sub_sat.u', 2), ('mad_hi.s', 3), ('mad_sat.s', 3), ('mad_sat.u', 3),
       ('hadd.u', 2), ('rhadd.s', 2), ('max.s', 2), ('abs_diff.s', 2))
for it in ('i16', 'i32', 'i64'):
    ii = '%j = fptoui float %x to i32\n' + ('%q = add i32 %j, 3\n' if it == 'i32' else '%%q = %s i32 %%j to %s\n' % ('zext' if it == 'i64' else 'trunc', it))
    for op in ('sdiv', 'udiv', 'srem', 'urem', 'mul'):
        ops.append((op + '.' + it, ii + '%%w = add %s %%q, 7\n%%o = %s %s %%q, %%w\n%%r = uitofp %s %%o to float\n' % (it, op, it, it), ''))
    for f, n in INT:
        nm = 'air.%s.%s' % (f, it); z = f in ('clz', 'ctz')
        ops.append((nm, ii + '%%o = call %s @%s(%s%s)\n%%r = uitofp %s %%o to float\n' % (it, nm, ', '.join([it + ' %q'] * n), ', i1 false' if z else '', it),
                    'declare %s @%s(%s%s)\n' % (it, nm, ', '.join([it] * n), ', i1' if z else '')))
FRAG = '''define <4 x float> @m(<4 x float> %%p) {
%%x = extractelement <4 x float> %%p, i64 0
%s%%v = insertelement <4 x float> %%p, float %%r, i64 1
ret <4 x float> %%v
}
%s
!air.fragment = !{!15}
!15 = !{ptr @m, !16, !18}
!16 = !{!17}
!17 = !{!"air.render_target", i32 0, i32 0, !"air.arg_type_name", !"float4"}
!18 = !{!19}
!19 = !{i32 0, !"air.position", !"air.center", !"air.no_perspective", !"air.arg_type_name", !"float4", !"air.arg_name", !"p"}
'''
KERN = '''define void @m(ptr addrspace(1) noundef "air-buffer-no-alias" %%b0, i32 %%t) {
%%x = load float, ptr addrspace(1) %%b0, align 4
%s%%g = getelementptr inbounds float, ptr addrspace(1) %%b0, i32 %%t
store float %%r, ptr addrspace(1) %%g, align 4
ret void
}
%s
!air.kernel = !{!15}
!15 = !{ptr @m, !16, !17}
!16 = !{}
!17 = !{!18, !19}
!18 = !{i32 0, !"air.buffer", !"air.location_index", i32 0, i32 1, !"air.read_write", !"air.address_space", i32 1, !"air.arg_type_size", i32 4, !"air.arg_type_align_size", i32 4, !"air.arg_type_name", !"float", !"air.arg_name", !"b"}
!19 = !{i32 1, !"air.thread_position_in_grid", !"air.arg_type_name", !"uint", !"air.arg_name", !"t"}
'''
VERT = '''define <4 x float> @m(i32 %%t) {
%%x = uitofp i32 %%t to float
%s%%v = insertelement <4 x float> zeroinitializer, float %%r, i64 1
ret <4 x float> %%v
}
%s
!air.vertex = !{!15}
!15 = !{ptr @m, !16, !18}
!16 = !{!17}
!17 = !{!"air.position", !"air.arg_type_name", !"float4"}
!18 = !{!19}
!19 = !{i32 0, !"air.vertex_id", !"air.arg_type_name", !"uint", !"air.arg_name", !"t"}
'''
def one(a):
    n, body, dec, st, tp = a
    f = D + st + '.' + n
    open(f + '.ll', 'w').write(PRE + tp % (body, dec) + MODS)
    r = subprocess.run([AS, f + '.ll', '-o', f + '.air'], capture_output=True, text=True)
    if r.returncode: return 'ERR %s %s' % (n, r.stderr[:200])
    if st == 'k': return 'K\t%s\t%s\tm\t-\n' % (st + '.' + n, f + '.air')
    return 'S\t%s\t%s\tm\t-\t%s\n' % (st + '.' + n, f + '.air', 'fragment' if st == 'f' else 'vertex')
with cf.ThreadPoolExecutor(8) as p:
    R = list(p.map(one, [(*o, s, t) for s, t in (('f', FRAG), ('k', KERN), ('v', VERT)) for o in ops]))
# a fragment that writes constants alone (reads nothing): RTX 20 to 40 compilers add a record with the colour (0x3e)
CONST = FRAG.replace('%%x = extractelement <4 x float> %%p, i64 0\n%s%%v = insertelement <4 x float> %%p, float %%r, i64 1\nret <4 x float> %%v',
                     'ret <4 x float> <float 0.0, float 1.0, float 0.0, float 1.0>') % ''
open(D + 'f.constant.ll', 'w').write(PRE + CONST + MODS)
r = subprocess.run([AS, D + 'f.constant.ll', '-o', D + 'f.constant.air'], capture_output=True, text=True)
R.append('ERR constant ' + r.stderr[:200] if r.returncode else 'S\tf.constant\t%sf.constant.air\tm\t-\tfragment\n' % D)
er = [r for r in R if r.startswith('ERR')]
if er: sys.exit('ws_ops: ' + er[0][:300])
open(D + 'jobs', 'w').writelines(R)
print('WS_OPS %d modules in %s' % (len(R), D))
