#!/usr/bin/env python3
"""SASS of an NVuc, through NVIDIA's own disassembler, and an instruction-level comparison of two NVuc.

nvdisasm (CUDA 13.5, PyPI wheel nvidia-cuda-nvdisasm, run only in the cloud harness, never redistributed) reads
the raw sm_120 code section of the NVuc (tools/nvuc.py code). Nothing here guesses an encoding.

usage: sass.py dis <x.nvuc>                       the code, one instruction per line, trailing BRA/NOP padding cut
       sass.py cmp <ours.nvuc> <driver.nvuc>      both side by side plus a summary: instruction count, memory and
                                                  barrier operations with their addressing, constant-bank words read
       sass.py capture <capture dir> [<driver capture dir>]
                                                  every NNN-*.air2nvvm.nvuc of a capture against the driver's NVuc
                                                  of the same SPIR-V (FNV-1a), from the same or another capture
env:   NVDISASM  path of nvdisasm (default: nvdisasm on PATH)
"""
import collections
import difflib
import os
import re
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import nvuc  # noqa: E402

MEM = re.compile(r'^(LDG|STG|LDS|STS|LDC|LDCU|ULDC|ATOMG|ATOMS|ATOM|RED|REDG|SUST|SULD|SUATOM|TEX|TLD|TLD4|TXQ|LD|ST|'
                 r'LDL|STL|BAR|MEMBAR|REDUX|SHFL|VOTE|MATCH|FENCE|CCTL|ERRBAR)\b')


def dis(path):
    code = nvuc.code(open(path, 'rb').read())
    with tempfile.NamedTemporaryFile(suffix='.bin') as f:
        f.write(code)
        f.flush()
        out = subprocess.run([os.environ.get('NVDISASM', 'nvdisasm'), '-b', 'SM120', '-hex', f.name],
                             check=True, capture_output=True, text=True).stdout
    ins = []
    for line in out.splitlines():
        m = re.match(r'\s*/\*([0-9a-f]{4,})\*/\s+(.*?)\s*;\s*(?:/\*.*)?$', line)
        if m:
            ins.append(re.sub(r'\s+', ' ', m.group(2)).strip())
    while ins and (ins[-1] == 'NOP' or re.fullmatch(r'BRA 0x[0-9a-f]+', ins[-1])):
        ins.pop()
    return ins


def opcode(i):
    s = re.sub(r'^@!?U?P\w+ ', '', i)
    return s.split(' ')[0]


def summary(ins):
    ops = collections.Counter(opcode(i).split('.')[0] for i in ins)
    mem = [re.sub(r'^@!?U?P\w+ ', '', i) for i in ins if MEM.match(re.sub(r'^@!?U?P\w+ ', '', i))]
    cbank = sorted(set(re.findall(r'c\[0x[0-9a-f]+\]\[0x[0-9a-f]+\]', ' '.join(ins))))
    return {'instructions': len(ins), 'ops': ops, 'mem': mem, 'cbank': cbank}


def cmp(a, b, name='', out=sys.stdout):
    A, B = dis(a), dis(b)
    sa, sb = summary(A), summary(B)
    memkind = lambda s: collections.Counter(m.split(' ')[0] for m in s['mem'])  # noqa: E731
    same_mem = memkind(sa) == memkind(sb)
    print(f'== {name or os.path.basename(a)}: ours {sa["instructions"]} / driver {sb["instructions"]} instructions; '
          f'memory/barrier ops {"same" if same_mem else "DIFFERENT"}; constant bank ours {sa["cbank"]} '
          f'driver {sb["cbank"]}', file=out)
    for kind in sorted(set(memkind(sa)) | set(memkind(sb))):
        print(f'   {kind:<28} ours {memkind(sa)[kind]:>2}  driver {memkind(sb)[kind]:>2}', file=out)
    for line in difflib.unified_diff(B, A, 'driver', 'ours', n=1, lineterm=''):
        print('   ' + line, file=out)
    return same_mem


def fnv1a(b):
    h = 0xcbf29ce484222325
    for x in b:
        h = ((h ^ x) * 0x100000001b3) & 0xffffffffffffffff
    return h


def capture(cap, drvcap=None):
    drvcap = drvcap or cap
    drv = {}
    for f in sorted(os.listdir(drvcap)):
        if f.endswith('.spv') and os.path.exists(os.path.join(drvcap, f[:-4] + '.icd.nvuc')):
            drv.setdefault(fnv1a(open(os.path.join(drvcap, f), 'rb').read()), os.path.join(drvcap, f[:-4] + '.icd.nvuc'))
    seen, ok = set(), True
    for f in sorted(os.listdir(cap)):
        if not f.endswith('.air2nvvm.nvuc'):
            continue
        base = f[:-len('.air2nvvm.nvuc')]
        h = fnv1a(open(os.path.join(cap, base + '.spv'), 'rb').read())
        if h in seen:
            continue
        seen.add(h)
        if h not in drv:
            print(f'== {base}: no driver NVuc for SPIR-V {h:016x}')
            ok = False
            continue
        ok &= cmp(os.path.join(cap, f), drv[h], f'{base} ({h:016x})')
    return ok


def main():
    a = sys.argv[1:]
    if len(a) == 2 and a[0] == 'dis':
        print('\n'.join(dis(a[1])))
    elif len(a) == 3 and a[0] == 'cmp':
        sys.exit(0 if cmp(a[1], a[2]) else 1)
    elif len(a) in (2, 3) and a[0] == 'capture':
        sys.exit(0 if capture(*a[1:]) else 1)
    else:
        raise SystemExit(__doc__)


if __name__ == '__main__':
    main()
