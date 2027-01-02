#!/usr/bin/env python3
"""WindowServer's pipelines on the CPU (NVGMetal P10, F4 "D2"): every function of QuartzCore, SkyLight and CoreImage
through ws_pipelines (NVGMetal's own plan: nvg_shader + measured S3 state + blob, with the bundle's layouts).

What is varied, because WindowServer's exact values are only known from the census of the F4 K1 (NVGMTLWindowServer.m):
  - function constants: every constant a function declares (air.function_constants) is given a value, never left to
    --fc-default: all zero; every bool true and every integer 1; every integer 2; and each bool true alone (up to 12).
    A vertex and a fragment that share a constant name get the same value (one MTLFunctionConstantValues per pipeline).
  - render state: BGRA8Unorm and RGBA16Float (EDR), premultiplied source-over blending, and BGRA8Unorm without
    blending; a fragment whose name says uint writes RG32Uint, without blending.
  - vertex for each fragment: CoreAnimation does not say which vertex function goes with which fragment, so each
    fragment is tried with the vertex of the same stem first (upsample_frag_lpf -> upsample_vert_lpf), then the library's
    other vertex functions of the same precision; the first one that compiles with all-zero constants is its pair. Every
    vertex function is also checked in at least one pair.
  - QuartzCore's 16 kernels with air.imageblock are expected refusals (tile memory): each has a non-tile twin (doc 12 §2).

WS_PIPELINES_ALL=1: every *.metallib of <metallib dir>, each its own library (named by its file).
usage: ws_pipelines.py <ws_pipelines binary> <NVIDIA lib dir> <metallib dir> <out dir> [jobs=4]
Writes <out>/results.tsv (one row per job), <out>/functions.tsv (one row per function: PASS if every variant of it
reached an S3 blob, else the first failure) and <out>/RESUMEN.md."""
import collections, concurrent.futures as cf, os, re, shutil, subprocess, sys
# llvm-dis for the function constants: $LLVM_DIS, else the first on PATH or in MacPorts' LLVM (the Mac: llvm-20)
DIS = os.environ.get('LLVM_DIS') or next((x for x in ('llvm-dis-18', 'llvm-dis-20', 'llvm-dis-19', 'llvm-dis') if shutil.which(x)), None) \
    or next((p for p in ('/opt/local/libexec/llvm-%d/bin/llvm-dis' % v for v in (20, 19, 18)) if os.access(p, os.X_OK)), None)
if not DIS: sys.exit('ws_pipelines.py: no llvm-dis (set LLVM_DIS)')

B, L, MLD, OUT = sys.argv[1:5]
J = int(sys.argv[5]) if len(sys.argv) > 5 else 4
X = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
R = X + '/shader/nvvm_graphics'
RUN = [B, 'run', L, R + '/air2nvvm/templates', R + '/interpose/dp-templates', X + '/metal/frontal/compute-layout',
       X + '/metal/frontal/graphics-layout']
LIBS = [('QuartzCore', 'QuartzCore.framework_Versions_A_Resources_default.metallib'),
        ('SkyLight', 'SkyLightShaders.air64.metallib'),
        ('CoreImage', 'CoreImage.framework_Versions_A_Resources_default.metallib')]
if os.environ.get('WS_PIPELINES_ALL') == '1':   # every metallib of the directory (system sweep: unknown opcodes, refusals)
    LIBS = [(f[:-len('.metallib')], f) for f in sorted(os.listdir(MLD)) if f.endswith('.metallib')]
TWINS = {  # QuartzCore's imageblock kernels and the functions that do the same without tile memory (doc 12 §2)
    'tile_downsample': 'downsample_{4,6,8}_frag, downsample_blur_{2,4}_frag', 'tile_simd_blur': 'narrow_blur_N_frag',
    'tile_average_luma': 'compute_average_luma, compute_sum_luma', 'variable_blur_copy_base_mip_compute': 'variable_blur_*_frag',
    'variable_blur_downsample_compute': 'variable_blur_downsample_frag, variable_blur_clamp_downsample_frag'}
os.makedirs(OUT + '/air', exist_ok=True)

# the function constants need llvm-dis on every function: in parallel, and kept in $WS_FUNCS_CACHE (json) for the next
# pass over the same libraries (test_generaciones.sh: one per generation)
import json
CACHE = os.environ.get('WS_FUNCS_CACHE')
known = json.load(open(CACHE)) if CACHE and os.path.exists(CACHE) else {}
def consts_of(air):
    ll = subprocess.run([DIS, air, '-o', '-'], capture_output=True, text=True).stdout
    nodes = dict(re.findall(r'^!(\d+) = (?:distinct )?!\{(.*)\}$', ll, re.M))
    m = re.search(r'^!air\.function_constants = !\{(.*)\}$', ll, re.M)
    consts = []
    for ref in re.findall(r'!(\d+)', m.group(1)) if m else []:
        c = re.match(r'.*?!"(\w+)", !"([^"]+)", i32 (\d+)', nodes.get(ref, ''))
        if c: consts.append((c.group(2), c.group(1), int(c.group(3))))
    return consts
listed = []   # (lib, type, name, air path)
for lib, suffix in LIBS:
    ml = [f for f in os.listdir(MLD) if f.endswith(suffix)]
    if len(ml) != 1: sys.exit('no single %s in %s' % (suffix, MLD))
    d = '%s/air/%s' % (OUT, lib); os.makedirs(d, exist_ok=True)
    lp = subprocess.run([B, 'list', os.path.join(MLD, ml[0]), d], capture_output=True, text=True)
    if lp.returncode and os.environ.get('WS_PIPELINES_ALL') == '1':   # e.g. a binary archive without an AIR slice
        print('SKIP %s: %s' % (lib, lp.stderr.strip()[-160:]), file=sys.stderr); continue
    lp.check_returncode(); out = lp.stdout
    for line in out.splitlines():
        _, ty, name, air = line.split('\t')
        listed.append((lib, ty, name, air))
def key(lib, ty, name, air): return '%s\t%s\t%s\t%d' % (lib, ty, name, os.path.getsize(air))
todo = [f for f in listed if key(*f) not in known]
with cf.ThreadPoolExecutor(max(J, os.cpu_count() or 4)) as ex:
    for f, c in zip(todo, ex.map(lambda f: consts_of(f[3]), todo)): known[key(*f)] = c
if CACHE and todo: json.dump(known, open(CACHE + '.tmp', 'w')); os.replace(CACHE + '.tmp', CACHE)
funcs = [(lib, ty, name, air, [tuple(c) for c in known[key(lib, ty, name, air)]]) for lib, ty, name, air in listed]   # (lib, type, name, air path, constants)

INTS = {'char', 'uchar', 'short', 'ushort', 'int', 'uint', 'long', 'ulong'}
def variants(consts):
    """name -> value assignments; one per variant (name 'v0', 'ones', ...)."""
    if not consts: return [('none', {})]
    bools = sorted({n for n, t, _ in consts if t == 'bool'}); ints = sorted({n for n, t, _ in consts if t in INTS})
    other = sorted({n for n, t, _ in consts if t not in INTS and t != 'bool'})
    base = {n: '0' for n in bools + ints + other}
    vs = [('zero', dict(base)), ('ones', dict(base, **{n: '1' for n in bools + ints}))]
    if ints: vs.append(('two', dict(base, **{n: '2' for n in ints})))
    for n in bools[:12]: vs.append(('only:' + n, dict(base, **{n: '1'})))
    return vs
def fc_text(consts, assign):
    if not consts: return '-'
    parts = []
    for n, t, i in consts:
        v = assign.get(n, '0')
        if t in ('float', 'half'): v = v + '.0'
        parts.append('%s=%s' % (n, v))
    return ','.join(parts)

def run_chunk(ch):
    """one process over the jobs in order; a crash ends it: that job is recorded with the signal and the rest go on in
    a new process"""
    res = {}
    while ch:
        p = subprocess.run(RUN, input=''.join(l for _, l in ch), capture_output=True, text=True)
        for line in p.stdout.splitlines():
            q = line.split('\t', 2)
            if len(q) == 3: res[q[0]] = (q[1], q[2])
        rest = [j for j in ch if j[0] not in res]
        if not rest: break
        err = (p.stderr.strip().splitlines() or [''])[-1][:200]
        res[rest[0][0]] = ('FAIL', 'crash\tws_pipelines ended with status %d on this job%s' % (p.returncode, ': ' + err if err else ''))
        ch = rest[1:]
    return res
def run_jobs(jobs):
    """jobs: [(id, line)] -> {id: (status, rest)}"""
    res = {}
    with cf.ThreadPoolExecutor(J) as ex:
        for r in ex.map(run_chunk, [jobs[i::J] for i in range(J)]): res.update(r)
    return res

def state_for(fname):
    if 'uint' in fname: return [('rg32uint', '103:0')]
    return [('bgra8+blend', '80:1'), ('rgba16f+blend', '115:1'), ('bgra8', '80:0')]

kernels = [f for f in funcs if f[1] == 'kernel']
verts = [f for f in funcs if f[1] == 'vertex']; frags = [f for f in funcs if f[1] == 'fragment']
def prec(n): return n[-3:] if n[-3:] in ('lpf', 'lph') else ''
def common(a, b):
    n = 0
    while n < min(len(a), len(b)) and a[n].lower() == b[n].lower(): n += 1
    return n
def candidates(fr):
    """the vertex functions to try with a fragment, best first: same stem (upsample_frag_lpf -> upsample_vert_lpf; fixed_frag_lph_*
    -> fixed_vert_lph_*), then the longest common name prefix (SkyLight: UberCompositeFragment -> UberCompositeVertex), then the
    general ones (std_vert0, image_rect_blit_vert), then the rest of the same precision"""
    lib, name = fr[0], fr[2]
    same = [v for v in verts if v[0] == lib and prec(v[2]) == prec(name)]
    stem = name.replace('_frag', '_vert')
    first = [v for v in same if v[2] == stem or (name.startswith('fixed_frag') and v[2].startswith('fixed_vert_' + name.split('_')[2]))]
    byprefix = sorted([v for v in same if common(v[2], name) >= 6], key=lambda v: -common(v[2], name))
    pref = [v for v in same if re.match(r'(std_vert|image_rect_blit_vert|SimpleVertex$|SimpleTextureLightingVertex)', v[2])]
    out = []
    for v in first + byprefix + pref + same:
        if v not in out: out.append(v)
    return out

# 1. pairs: the first vertex that compiles with each fragment (all-zero constants, BGRA8 + blending)
jobs, plan = [], {}
for fi, fr in enumerate(frags):
    for vi, v in enumerate(candidates(fr)):
        assign = variants(v[4] + fr[4])[0][1]
        st = state_for(fr[2])[0][1]
        jid = 'p%d.%d' % (fi, vi)
        plan[jid] = (fr, v)
        jobs.append((jid, 'R\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n' % (jid, v[3], v[2], fc_text(v[4], assign), fr[3], fr[2], fc_text(fr[4], assign), st)))
pres = run_jobs(jobs)
pair, pair_err = {}, {}
for jid in sorted(plan, key=lambda j: tuple(int(x) for x in j[1:].split('.'))):
    fr, v = plan[jid]
    if fr[2] in pair: continue
    if pres[jid][0] == 'OK': pair[fr[2]] = v
    else: pair_err.setdefault(fr[2], (v[2], pres[jid][1]))

# 2. every variant: kernels alone, each fragment with its pair, each vertex unpaired so far with its stem fragment
jobs, meta = [], {}
def add(jid, line, lib, fn, desc): jobs.append((jid, line)); meta[jid] = (lib, fn, desc)
for k in kernels:
    for vn, assign in variants(k[4]):
        jid = 'k:%s:%s:%s' % (k[0], k[2], vn)
        add(jid, 'K\t%s\t%s\t%s\t%s\n' % (jid, k[3], k[2], fc_text(k[4], assign)), k[0], k[2], vn)
paired_verts = set()
for fr in frags:
    v = pair.get(fr[2]) or (candidates(fr)[0] if candidates(fr) else None)
    if v is None: continue
    paired_verts.add(v[2] + '@' + v[0])
    for vn, assign in variants(v[4] + fr[4]):
        for sn, st in state_for(fr[2]):
            jid = 'r:%s:%s+%s:%s:%s' % (fr[0], v[2], fr[2], vn, sn)
            add(jid, 'R\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n' % (jid, v[3], v[2], fc_text(v[4], assign), fr[3], fr[2], fc_text(fr[4], assign), st),
                fr[0], fr[2], '%s with %s, %s' % (vn, v[2], sn))
for v in verts:
    if v[2] + '@' + v[0] in paired_verts: continue
    cands = [f for f in frags if f[0] == v[0] and prec(f[2]) == prec(v[2])]
    stem = [f for f in cands if f[2] == v[2].replace('_vert', '_frag')]
    for fr in (stem + cands)[:1]:
        for vn, assign in variants(v[4] + fr[4]):
            jid = 'v:%s:%s+%s:%s' % (v[0], v[2], fr[2], vn)
            add(jid, 'R\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t80:1\n' % (jid, v[3], v[2], fc_text(v[4], assign), fr[3], fr[2], fc_text(fr[4], assign)),
                v[0], v[2], '%s with %s' % (vn, fr[2]))
# 3. what has no pair at all (a library holding one vertex or one fragment: Dawn, SPIRV-Cross, ANGLE): the stage alone
for fr in frags:
    if candidates(fr): continue
    for vn, assign in variants(fr[4]):
        jid = 's:%s:%s:%s' % (fr[0], fr[2], vn)
        add(jid, 'S\t%s\t%s\t%s\t%s\tfragment\n' % (jid, fr[3], fr[2], fc_text(fr[4], assign)), fr[0], fr[2], vn + ', alone')
for v in verts:
    if v[2] + '@' + v[0] in paired_verts or any(f[0] == v[0] and prec(f[2]) == prec(v[2]) for f in frags): continue
    for vn, assign in variants(v[4]):
        jid = 's:%s:%s:%s' % (v[0], v[2], vn)
        add(jid, 'S\t%s\t%s\t%s\t%s\tvertex\n' % (jid, v[3], v[2], fc_text(v[4], assign)), v[0], v[2], vn + ', alone')
res = run_jobs(jobs)

with open(OUT + '/results.tsv', 'w') as t:
    for jid, _ in jobs:
        lib, fn, desc = meta[jid]; st, rest = res[jid]
        t.write('\t'.join([lib, fn, desc, st, rest.replace('\t', ' | ')]) + '\n')
# per function: a fragment's rows, a vertex's rows as the vertex of any pair, a kernel's rows
rows = collections.defaultdict(list)
for jid, _ in jobs:
    lib, fn, desc = meta[jid]; rows[(lib, fn)].append((desc, res[jid]))
    if jid.startswith('r:'):
        vname = jid.split(':')[2].split('+')[0]; rows[(lib, vname)].append(('as the vertex of ' + fn + ', ' + desc, res[jid]))
summary = collections.Counter(); fails = []
with open(OUT + '/functions.tsv', 'w') as t:
    for f in funcs:
        lib, ty, name = f[0], f[1], f[2]
        rs = rows.get((lib, name), [])
        bad = [(d, r) for d, r in rs if r[0] != 'OK']
        ok = sum(1 for _, r in rs if r[0] == 'OK')
        twin = next((v for k, v in TWINS.items() if name.startswith(k)), None)
        if not rs: verdict, why = 'NOT RUN', pair_err.get(name, ('', 'no vertex function to pair with'))[1]
        elif not bad: verdict, why = 'PASS', ''
        elif ok: verdict, why = 'PARTIAL', '%d/%d variants; first failure (%s): %s' % (ok, len(rs), bad[0][0], bad[0][1][1])
        else: verdict, why = 'FAIL', bad[0][1][1]
        if verdict != 'PASS' and twin and 'imageblock' in why: verdict = 'TWIN'
        if verdict == 'FAIL' and ty == 'fragment' and name not in pair:
            why = 'no vertex function pairs with it; with %s: %s' % pair_err.get(name, ('?', why))
        summary[(lib, verdict)] += 1
        if verdict not in ('PASS', 'TWIN'): fails.append((lib, ty, name, verdict, why))
        t.write('\t'.join([lib, ty, name, verdict, str(len(rs)), (pair[name][2] if name in pair else ''), why.replace('\t', ' | ')]) + '\n')
def cause(r):
    if 'crash' in r: return "NVIDIA's compiler crashes (the process dies: in WindowServer, WindowServer dies)"
    if 'imageblock' in r: return 'imageblock (tile memory): expected, has a non-tile twin'
    if re.search(r'set 3 binding 19\d', r): return 'framebuffer fetch [[color(n)]] (set 3, binding 192+n): not in NVGMetal\'s graphics layout'
    m = re.search(r'(\w+) NVuc has section kind (0x[0-9a-f]+)', r)
    if m: return 'S3: %s NVuc section kind %s, no S3 export of that stage has shown it' % (m.group(1), m.group(2))
    m = re.search(r'opcode (0x[0-9a-f]+)|opclass\.h\), (0x[0-9a-f]+)', r)
    if m: return 'S3 state: opcode %s has no memory class (nvg_s3_opclass.h)' % (m.group(1) or m.group(2))
    if 'is_null_texture' in r: return 'is_null_texture of a bound texture (null descriptor handle not measured)'
    if 'atomic' in r: return 'threadgroup atomics (no GLSL shared-atomics oracle)'
    if 'nvg_s3_compile 4' in r: return "NVIDIA's compiler returns no NVuc (nvg_s3_compile 4)"
    return r[:160]
bycause = collections.defaultdict(set); example = {}
for jid, line in jobs:
    st, rest = res[jid]
    if st == 'OK': continue
    lib, fn, desc = meta[jid]; c = cause(rest)
    bycause[c].add('%s/%s' % (lib, fn))
    if jid.startswith('r:') or jid.startswith('v:'): bycause[c].add('%s/%s' % (lib, jid.split(':')[2].split('+')[0]))
    example.setdefault(c, line.rstrip('\n'))
with open(OUT + '/causes.tsv', 'w') as t:
    for c, fs in sorted(bycause.items(), key=lambda x: -len(x[1])): t.write('%d\t%s\t%s\t%s\n' % (len(fs), c, ' '.join(sorted(fs)), example[c]))
with open(OUT + '/RESUMEN.md', 'w') as m:
    m.write('# Pipelines de WindowServer por la ruta de NVGMetal (CPU)\n\n')
    m.write('nvg_shader + estado S3 medido + blob, con los layouts del bundle (metal/frontal/compute-layout, graphics-layout). '
            'Compilador de NVIDIA 620.85.02 sin modificar, sin GPU. Variantes: constantes de función a 0, a 1, enteros a 2 y cada bool '
            'solo; BGRA8 y RGBA16F con mezcla premultiplicada y BGRA8 sin mezcla.\n\n')
    m.write('| biblioteca | PASS | gemelo (imageblock) | PARCIAL | FAIL | sin ejecutar |\n|---|---|---|---|---|---|\n')
    for lib, _ in LIBS:
        m.write('| %s | %d | %d | %d | %d | %d |\n' % (lib, summary[(lib, 'PASS')], summary[(lib, 'TWIN')], summary[(lib, 'PARTIAL')],
                                                    summary[(lib, 'FAIL')], summary[(lib, 'NOT RUN')]))
    m.write('\nTotal: %d funciones, %d trabajos. Trabajo de ejemplo de cada causa en causes.tsv (se repite con ws_pipelines run).\n\n' % (len(funcs), len(jobs)))
    m.write('## Por causa (funciones afectadas; un par cuenta su vértice y su fragmento)\n\n')
    for c, fs in sorted(bycause.items(), key=lambda x: -len(x[1])):
        m.write('- **%d** %s: %s\n' % (len(fs), c, ', '.join(sorted(fs))))
    m.write('\n## Por función\n\n')
    for lib, ty, name, verdict, why in fails:
        m.write('- %s / %s (%s) %s: %s\n' % (lib, name, ty, verdict, why[:400]))
print(' '.join('%s:%s=%d' % (k[0], k[1], v) for k, v in sorted(summary.items())), 'jobs', len(jobs))
