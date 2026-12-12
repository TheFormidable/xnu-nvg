#!/usr/bin/env python3
"""Jobs for ws_gpu (WindowServer's pipelines on the GPU, through the installed NVGMetal): the same functions, function
constants, render states and vertex candidates as ws_pipelines.py (the CPU check), written for the Mac harness, which
picks the pair on the GPU (first candidate whose all-zero pipeline the driver builds).
usage: ws_gpu_jobs.py <lst binary> <metallib dir> <out jobs.tsv>
lines (tab separated; fc = name|type|value;... or -):
  K lib kernel variant fc
  P lib fragment cand vertex variant vfc ffc state     (cand = candidate index, 0 first; state = format:blend[,..])
  V lib vertex fragment variant vfc ffc state           (vertices no pair uses; the harness skips those a pair used)"""
import os, re, subprocess, sys, tempfile
LST, MLD, OUT = sys.argv[1:4]
LIBS = [('QuartzCore', 'QuartzCore.framework/Versions/A/Resources/default.metallib'),
        ('SkyLight', 'SkyLightShaders.air64.metallib'),
        ('CoreImage', 'CoreImage.framework/Versions/A/Resources/default.metallib')]
tmp = tempfile.mkdtemp()
funcs = []
for lib, suffix in LIBS:
    ml = [os.path.join(r, f) for r, _, fs in os.walk(MLD) for f in fs if os.path.join(r, f).endswith(suffix)]
    if len(ml) != 1: sys.exit('no single %s in %s: %s' % (suffix, MLD, ml))
    d = os.path.join(tmp, lib); os.makedirs(d)
    for line in subprocess.run([LST, ml[0], d], capture_output=True, text=True, check=True).stdout.splitlines():
        _, ty, name, air = line.split('\t')
        ll = subprocess.run(['llvm-dis-18', air, '-o', '-'], capture_output=True, text=True).stdout
        nodes = dict(re.findall(r'^!(\d+) = (?:distinct )?!\{(.*)\}$', ll, re.M))
        m = re.search(r'^!air\.function_constants = !\{(.*)\}$', ll, re.M)
        consts = []
        for ref in re.findall(r'!(\d+)', m.group(1)) if m else []:
            c = re.match(r'.*?!"(\w+)", !"([^"]+)", i32 (\d+)', nodes.get(ref, ''))
            if c: consts.append((c.group(2), c.group(1), int(c.group(3))))
        funcs.append((lib, ty, name, consts))
INTS = {'char', 'uchar', 'short', 'ushort', 'int', 'uint', 'long', 'ulong'}
def variants(consts):
    if not consts: return [('none', {})]
    bools = sorted({n for n, t, _ in consts if t == 'bool'}); ints = sorted({n for n, t, _ in consts if t in INTS})
    other = sorted({n for n, t, _ in consts if t not in INTS and t != 'bool'})
    base = {n: '0' for n in bools + ints + other}
    vs = [('zero', dict(base)), ('ones', dict(base, **{n: '1' for n in bools + ints}))]
    if ints: vs.append(('two', dict(base, **{n: '2' for n in ints})))
    for n in bools[:12]: vs.append(('only:' + n, dict(base, **{n: '1'})))
    return vs
def fc(consts, a):
    return ';'.join('%s|%s|%s' % (n, t, a.get(n, '0')) for n, t, _ in consts) or '-'
def states(f): return ['103:0'] if 'uint' in f else ['80:1', '115:1', '80:0']
kernels = [f for f in funcs if f[1] == 'kernel']; verts = [f for f in funcs if f[1] == 'vertex']; frags = [f for f in funcs if f[1] == 'fragment']
def prec(n): return n[-3:] if n[-3:] in ('lpf', 'lph') else ''
def common(a, b):
    n = 0
    while n < min(len(a), len(b)) and a[n].lower() == b[n].lower(): n += 1
    return n
def candidates(fr):
    lib, name = fr[0], fr[2]
    same = [v for v in verts if v[0] == lib and prec(v[2]) == prec(name)]
    stem = name.replace('_frag', '_vert')
    first = [v for v in same if v[2] == stem or (name.startswith('fixed_frag') and v[2].startswith('fixed_vert_' + name.split('_')[2]))]
    byprefix = sorted([v for v in same if common(v[2], name) >= 6], key=lambda v: -common(v[2], name))
    pref = [v for v in same if re.match(r'(std_vert|image_rect_blit_vert|SimpleVertex$|SimpleTextureLightingVertex)', v[2])]
    out = []
    for v in first + byprefix + pref + same:
        if v not in out: out.append(v)
    return out[:8]
n = 0
with open(OUT, 'w') as o:
    for k in kernels:
        for vn, a in variants(k[3]): o.write('K\t%s\t%s\t%s\t%s\n' % (k[0], k[2], vn, fc(k[3], a))); n += 1
    for fr in frags:
        for ci, v in enumerate(candidates(fr)):
            for vn, a in variants(v[3] + fr[3]):
                for st in states(fr[2]):
                    o.write('P\t%s\t%s\t%d\t%s\t%s\t%s\t%s\t%s\n' % (fr[0], fr[2], ci, v[2], vn, fc(v[3], a), fc(fr[3], a), st)); n += 1
    for v in verts:
        cands = [f for f in frags if f[0] == v[0] and prec(f[2]) == prec(v[2])]
        stem = [f for f in cands if f[2] == v[2].replace('_vert', '_frag')]
        for fr in (stem + cands)[:1]:
            for vn, a in variants(v[3] + fr[3]):
                o.write('V\t%s\t%s\t%s\t%s\t%s\t%s\t80:1\n' % (v[0], v[2], fr[2], vn, fc(v[3], a), fc(fr[3], a))); n += 1
import collections
print('funciones', len(funcs), collections.Counter((f[0], f[1]) for f in funcs), 'lineas', n)
