#!/usr/bin/env python3
"""Classify every entry function of a real-AIR corpus through air2nvvm and NVIDIA's compiler (CPU only).

usage: classify_corpus.py <corpus out dir> <results dir> [--air2nvvm BIN] [--probe BIN] [--lib DIR] [--jobs N] [--opt L]

For each module (*.air next to its *.ll, as tools/compile_air_corpus.sh writes them) and each entry in
!air.kernel / !air.vertex / !air.fragment / mesh / object / intersection / visible, it runs
  air2nvvm --classify  ->  air2glvc.py  ->  GLVDeserializeGLVC + GLVCompileNVVMIRToUCode (probe_stages)
and files the function under one of:
  compiled-unverified   NVIDIA compiled it to sm_120 ucode; nothing has run it on the GPU yet
  pending-intrinsic     an air.* intrinsic air2nvvm does not lower yet
  pending-metadata      an argument/output/interpolation kind, function constant or stage not handled yet
  pending-resource      a resource form not handled yet (argument-buffer textures, ...)
  pending-stage         mesh / object / intersection / visible functions
  legalization-error    air2nvvm could not legalize the IR (verifier, address spaces, ...)
  nvidia-compiler-error NVIDIA's deserializer or compiler refused or crashed
Writes results.json, results.tsv and summary.md into the results dir.
"""
import collections
import concurrent.futures as cf
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import air2glvc  # noqa: E402
import nvuc  # noqa: E402

STAGES = ('kernel', 'vertex', 'fragment', 'mesh', 'object', 'intersection', 'visible')


def entries(ll):
    """[(stage, function name)] from the AIR text's named metadata."""
    nodes = dict(re.findall(r'^!(\d+) = (?:distinct )?!\{(.*)\}$', ll, re.M))
    out = []
    for st in STAGES:
        m = re.search(r'^!air\.%s = !\{(.*)\}$' % st, ll, re.M)
        if not m:
            continue
        for ref in re.findall(r'!(\d+)', m.group(1)):
            f = re.search(r'@([\w.$]+|"[^"]+")', nodes.get(ref, ''))
            if f:
                out.append((st, f.group(1).strip('"')))
    return out


def varying_keys(ll):
    """Every varying key of the module (vertex outputs and fragment inputs), each given one Location."""
    keys = set(re.findall(r'!"air\.vertex_output", !"([^"]+)"', ll))
    keys |= set(re.findall(r'!"air\.fragment_input", !"([^"]+)"', ll))
    return {k: i for i, k in enumerate(sorted(keys))}


def run_one(job):
    air, stage, fn, outdir, opts = job
    base = os.path.join(outdir, re.sub(r'[^\w.-]', '_', os.path.relpath(air, opts['corpus']).replace('/', '__')) + '__' + fn)
    rec = {'module': os.path.relpath(air, opts['corpus']), 'entry': fn, 'stage': stage}
    if stage not in ('kernel', 'vertex', 'fragment'):
        rec.update(category='pending-stage', message=f'{stage} functions are not translated yet')
        return rec
    link = ','.join(f'{k}={v}' for k, v in opts['links'].get(air, {}).items())
    cmd = [opts['air2nvvm'], air, '--entry', fn, '--classify', '-o', base + '.bc', '--reflect', base + '.json', '--local-size', '64,1,1', '--fc-default']
    if link:
        cmd += ['--link', link]
    p = subprocess.run(cmd, capture_output=True, text=True, timeout=120)
    try:
        j = json.loads(p.stdout.strip().splitlines()[-1])
    except Exception:
        rec.update(category='legalization-error', message=(p.stderr or p.stdout)[-300:] or f'air2nvvm exit {p.returncode}')
        return rec
    if j['status'] != 'ok':
        cat = {'intrinsic': 'pending-intrinsic', 'metadata': 'pending-metadata', 'resource': 'pending-resource',
               'stage': 'pending-stage'}.get(j['category'], 'legalization-error')
        rec.update(category=cat, message=j['message'])
        return rec
    rec['air_intrinsics'] = j['air_intrinsics']
    rec['resources'] = [r['kind'] for r in j['resources']]
    open(base + '.glvc', 'wb').write(air2glvc.pack(open(base + '.bc', 'rb').read(), j, opts['templates'], opts.get('opt')))
    if os.path.exists(base + '.nvuc'):
        os.remove(base + '.nvuc')
    env = dict(os.environ, NOTRACE='1', STAGES='reload,compile', GLVCIN=base + '.glvc', UCOUT=base + '.nvuc')
    try:
        c = subprocess.run([opts['probe'], opts['lib'], '3'], env=env, capture_output=True, text=True, timeout=300)
        log, code = c.stdout + c.stderr, c.returncode
    except subprocess.TimeoutExpired:
        log, code = 'timeout', -1
    m = re.search(r'\[compile\] rc=(\d+)', log)
    if code == 0 and m and m.group(1) == '0' and os.path.exists(base + '.nvuc'):
        info, _ = nvuc.parse(open(base + '.nvuc', 'rb').read())
        code_bytes = len(nvuc.code(open(base + '.nvuc', 'rb').read()))
        rec.update(category='compiled-unverified', instructions=code_bytes // 16, nvuc=os.path.basename(base + '.nvuc'))
    else:
        rr = re.search(r'\[reload\] rc=(\d+)', log)
        rec.update(category='nvidia-compiler-error',
                   message=f'exit {code}; reload rc={rr.group(1) if rr else "?"}; compile rc={m.group(1) if m else "?"}')
    return rec


def main():
    a = sys.argv[1:]
    if len(a) < 2:
        raise SystemExit(__doc__)
    corpus, outdir = os.path.abspath(a[0]), os.path.abspath(a[1])
    get = lambda k, d: a[a.index(k) + 1] if k in a else d  # noqa: E731
    opts = {'corpus': corpus, 'air2nvvm': get('--air2nvvm', '/home/user/nv/air2nvvm'), 'probe': get('--probe', '/home/user/nv/probe_stages3'),
            'lib': get('--lib', '/home/user/nv/L'), 'templates': os.path.join(HERE, '..', 'air2nvvm', 'templates'),
            'opt': get('--opt', None), 'links': {}}
    work = os.path.join(outdir, 'work')
    os.makedirs(work, exist_ok=True)
    jobs = []
    for root, _, files in os.walk(corpus):
        for f in sorted(files):
            if not f.endswith('.air'):
                continue
            air = os.path.join(root, f)
            llp = air[:-4] + '.ll'
            if not os.path.exists(llp):
                continue
            ll = open(llp, errors='replace').read()
            opts['links'][air] = varying_keys(ll)
            for st, fn in entries(ll):
                jobs.append((air, st, fn, work, opts))
    res = []
    with cf.ThreadPoolExecutor(int(get('--jobs', '8'))) as ex:
        for r in ex.map(run_one, jobs):
            res.append(r)
    res.sort(key=lambda r: (r['module'], r['entry']))
    json.dump(res, open(os.path.join(outdir, 'results.json'), 'w'), indent=1)
    with open(os.path.join(outdir, 'results.tsv'), 'w') as t:
        t.write('module\tentry\tstage\tcategory\tinstructions\tmessage\n')
        for r in res:
            t.write(f"{r['module']}\t{r['entry']}\t{r['stage']}\t{r['category']}\t{r.get('instructions', '')}\t{r.get('message', '')[:300]}\n")
    by = collections.Counter(r['category'] for r in res)
    by_stage = collections.Counter((r['stage'], r['category']) for r in res)
    pend = collections.Counter()
    for r in res:
        if r['category'] == 'pending-intrinsic':
            for s in r['message'].split('; '):
                pend[re.sub(r'^AIR intrinsic not supported yet: ', '', s)] += 1
    other = collections.Counter(r['message'][:90] for r in res if r['category'] not in ('compiled-unverified', 'pending-intrinsic'))
    with open(os.path.join(outdir, 'summary.md'), 'w') as s:
        s.write(f'# air2nvvm over the real-AIR corpus\n\n{len(res)} entry functions in {len(opts["links"])} modules.\n\n')
        s.write('| category | functions |\n|---|---|\n')
        for k, v in by.most_common():
            s.write(f'| {k} | {v} |\n')
        s.write('\n| stage | category | functions |\n|---|---|---|\n')
        for (st, k), v in sorted(by_stage.items()):
            s.write(f'| {st} | {k} | {v} |\n')
        s.write('\n## Pending AIR intrinsics (functions blocked by each)\n\n')
        for k, v in pend.most_common():
            s.write(f'- `{k}`: {v}\n')
        s.write('\n## Other refusals\n\n')
        for k, v in other.most_common(40):
            s.write(f'- {v} x {k}\n')
    print(open(os.path.join(outdir, 'summary.md')).read())


if __name__ == '__main__':
    main()
