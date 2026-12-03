#!/usr/bin/env python3
"""Run the SPIR-V oracle corpus through NVIDIA's SOLID path on the CPU (no GPU).

For every shader: GLVLowerToNVVMIR -> GLVSerializeModule (NVVM bitcode) -> GLVSerializeGLVC
-> GLVCompileNVVMIRToUCode (NVuc), then in a *fresh process* GLVDeserializeGLVC -> compile
again, and compare normalized NVuc hashes (reproducibility + IR re-entry without SPIR-V).
usage: run_corpus.py <probe_stages binary> <lib dir> <shader dir> <out dir> [sm=1200]
"""
import json, subprocess, sys, os, re, hashlib
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'tools'))
import nvuc, glvc

MODEL = {'vert': 0, 'tesc': 1, 'tese': 2, 'geom': 3, 'frag': 4, 'comp': 5,
         'rgen': 0x14c1, 'task': 0x14f4, 'mesh': 0x14f5}

def run(probe, lib, env, args, cwd):
    e = dict(os.environ, NOTRACE='1', **env)
    p = subprocess.run([probe, lib, '3', *args], cwd=cwd, env=e, capture_output=True, text=True, timeout=600)
    return p.returncode, p.stdout + p.stderr

def main():
    probe, lib, sdir, out = sys.argv[1:5]; sm = sys.argv[5] if len(sys.argv) > 5 else '1200'
    out = Path(out); out.mkdir(parents=True, exist_ok=True); results = {}
    for spv in sorted(Path(sdir).glob('*.spv')):
        name = spv.name[:-4]; stage = name.rsplit('.', 1)[-1]; r = {'stage': stage}
        o = {k: str(out / f'{name}.{k}') for k in ('bc', 'glvc', 'nvuc', 'reload.nvuc')}
        rc, log = run(probe, lib, {'STAGES': 'lower,serialize,glvc,compile', 'COPY': 'creq:8<out:20',
                                   'BCOUT': o['bc'], 'GLVCOUT': o['glvc'], 'UCOUT': o['nvuc']},
                      [f'in:0=@{spv.resolve()}', 'in:70=smain', f'in:78=d{MODEL[stage]}', f'creq:10=d{sm}'], sdir)
        m = re.search(r'\[lower\] rc=(\d+)', log); r['lower_rc'] = int(m.group(1)) if m else None
        m = re.search(r'\[compile\] rc=(\d+)', log); r['compile_rc'] = int(m.group(1)) if m else None
        f = re.search(r'FAULT in (\w+) rip=(\S+)', log)
        if f: r['fault'] = f'{f.group(1)} at {f.group(2)}'
        if rc not in (0,) and not f: r['exit'] = rc
        if Path(o['bc']).exists():
            r['bitcode_bytes'] = Path(o['bc']).stat().st_size
            subprocess.run(['llvm-dis-18', o['bc'], '-o', str(out / f'{name}.ll')])
        if Path(o['glvc']).exists():
            g = glvc.split(Path(o['glvc']).read_bytes()); r['glvc'] = g['info']
            (out / f'{name}.yaml').write_bytes(g['yaml'])
        if Path(o['nvuc']).exists() and r.get('compile_rc') == 0:
            nb, info = nvuc.normalize(Path(o['nvuc']).read_bytes())
            r['nvuc'] = {'bytes': info['total'], 'instructions': len(nvuc.code(Path(o['nvuc']).read_bytes())) // 16,
                         'sections': [s['kind'] for s in info['sections']], 'sha256_norm': hashlib.sha256(nb).hexdigest()}
            rc2, log2 = run(probe, lib, {'STAGES': 'reload,compile', 'GLVCIN': o['glvc'], 'UCOUT': o['reload.nvuc']}, [], sdir)
            if Path(o['reload.nvuc']).exists():
                nb2, _ = nvuc.normalize(Path(o['reload.nvuc']).read_bytes())
                r['glvc_reload_identical'] = hashlib.sha256(nb2).hexdigest() == r['nvuc']['sha256_norm']
            else:
                r['glvc_reload_identical'] = False; r['reload_log'] = log2[-300:]
        results[name] = r
        print(name, json.dumps(r)[:200], flush=True)
    (out / 'results.json').write_text(json.dumps(results, indent=1, sort_keys=True))

if __name__ == '__main__':
    main()
