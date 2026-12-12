#!/usr/bin/env python3
"""pb49 decoder: the op word of each atomic, as the driver's own lowering writes it.

usage: atomic_ops.py RUN_DIR [llvm-dis]
RUN_DIR is a pb49 run (research/nvvm_graphics/pb/runs/pb49-<date>, or the unpacked pb49.tar.xz): hook-o1/NNN-*-main.spv is the
SPIR-V each compile got, NNN-*-main.icd.glvc the GLVC the driver made of it (bitcode at its end, tools/glvc.py). The
SPIR-V is matched to oracle/atomics/atomics_spv.h by FNV-1a, so the name (a_<sh|bf>_<op>_<u|n>) comes from the shader and not
from the order of the dumps. Prints, per shader, the nv.glv.atomic_* calls of its bitcode (op word = (op << 16) | flags) and
then one line per (storage, op, used) that is ready to put in air2nvvm's table. Reads only; nothing is guessed: a shader
with no dump, or with no atomic call, is listed as such."""
import glob, os, re, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import glvc

HDR = os.path.join(HERE, '..', 'pb', 'oracle', 'atomics', 'atomics_spv.h')

def fnv(b):
    h = 0xcbf29ce484222325
    for x in b:
        h = ((h ^ x) * 0x100000001b3) & 0xffffffffffffffff
    return h

def names():
    return {int(m.group(2), 16): m.group(1) for m in re.finditer(r'/\* (\w+): \d+ B, fnv ([0-9a-f]{16}) \*/', open(HDR).read())}

CALL = re.compile(r'call\s+(\S+)\s+@(nv\.glv\.atomic_p(\d)_(\w+))\((.*)\)')

def calls(bc, dis):
    out = subprocess.run([dis, '-', '-o', '-'], input=bc, capture_output=True)
    if out.returncode:
        raise SystemExit('%s failed: %s' % (dis, out.stderr.decode()[:200]))
    r = []
    for line in out.stdout.decode().splitlines():
        m = CALL.search(line)
        if m:
            args = [a.strip() for a in re.split(r',\s*(?![^()]*\))', m.group(5))]
            r.append((m.group(2), args))
    return r

def main():
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    run, dis = sys.argv[1], (sys.argv[2] if len(sys.argv) > 2 else 'llvm-dis')
    by = names()
    seen = {}
    for spv in sorted(glob.glob(os.path.join(run, '**', '*.spv'), recursive=True)):
        n = by.get(fnv(open(spv, 'rb').read()))
        if not n:
            continue
        g = spv[:-4] + '.icd.glvc'
        if not os.path.exists(g):
            seen[n] = None
            continue
        seen[n] = calls(glvc.split(open(g, 'rb').read())['bc'], dis)
    table = []
    for n in by.values():
        c = seen.get(n, 'missing')
        if c == 'missing':
            print('%-14s no dump' % n)
        elif c is None:
            print('%-14s dump without icd.glvc' % n)
        elif not c:
            print('%-14s no nv.glv.atomic call (the driver lowered it another way)' % n)
        else:
            for f, a in c:
                print('%-14s %s(%s)' % (n, f, ', '.join(a)))
                try:
                    w = int(a[2].split()[-1])
                    table.append((n, f, w >> 16, w & 0xffff))
                except (ValueError, IndexError):
                    pass
    print('\n# name  function  op  flags   (op word = op << 16 | flags)')
    for n, f, op, fl in table:
        print('%-14s %-22s %3d %d' % (n, f, op, fl))

if __name__ == '__main__':
    main()
