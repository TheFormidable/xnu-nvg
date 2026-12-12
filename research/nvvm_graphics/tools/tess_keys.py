#!/usr/bin/env python3
"""pb52 (pb51's k_* pipelines): which part of each stage's 16-byte pipeline-binary key (two 8-byte halves) follows what.
Each k_* pipeline is the quad/equal/ccw base with one change (k_again: none; k_vsjunk, k_tcjunk, k_tejunk: that stage's
code only; k_tezw: the evaluation stage reads the control points' z and w; k_fsxy: the fragment reads two components of the
evaluation output less). For every stage the table says, per change, which halves differ from the base: that is what the donors of a
four-stage pipeline have to reproduce. usage: tess_keys.py <o1 dir of a --widened-tess run> [prefix [base name]]"""
import glob
import os
import subprocess
import sys
import tempfile

here = os.path.dirname(os.path.abspath(__file__))


def stages(o1):
    with tempfile.NamedTemporaryFile('r', suffix='.txt') as t:
        subprocess.run([sys.executable, os.path.join(here, 's3_states.py'), o1, t.name], check=True, stdout=subprocess.DEVNULL)
        return {l.split()[0]: l.split()[1] for l in open(t.name) if l.strip() and not l.startswith('#')}


def main(o1, prefix='k_', basename='k_base'):
    st = stages(o1)
    keys = {}
    for p in sorted(glob.glob(os.path.join(o1, prefix + '*-*.key'))):
        n = os.path.basename(p)[:-4]
        name, _ = n.rsplit('-', 1)
        keys.setdefault(name, {})[{'6': 'control', '7': 'eval'}.get(st.get(n, '?'), st.get(n, '?'))] = open(p, 'rb').read()
    if basename not in keys:
        print('TESS_KEYS no base pipeline: run pb51 with this build (--widened-tess)')
        return 1
    base = keys[basename]
    print(f'stage keys of {basename}:')
    for s, k in sorted(base.items()):
        print(f'  {s:9} {k[:8].hex()} {k[8:16].hex()} {k[16:].hex()}')
    print('change -> stage: which halves differ from the base (A = bytes 0-7, B = bytes 8-15, T = tail 16-19)')
    for name in sorted(keys):
        if name == basename:
            continue
        row = []
        for s in sorted(base):
            k = keys[name].get(s)
            if k is None:
                row.append(f'{s}=missing')
                continue
            d = ''.join(c for c, a, b in (('A', k[:8], base[s][:8]), ('B', k[8:16], base[s][8:16]), ('T', k[16:], base[s][16:])) if a != b)
            row.append(f'{s}={d or "same"}')
        print(f'  {name:9} ' + '  '.join(row))
    print('TESS_KEYS PASS')
    return 0


if __name__ == '__main__':
    sys.exit(main(*sys.argv[1:4]))
