#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""check_witness.py witness_<build>.h [KCDIR]

Runs the kext's raw-offset witness check (nvga_witness_missing) offline, against the kernel collections of any macOS:
every row's bytes must be inside its function's window. Reads only. Exit 1 when a row is missing.
"""
import importlib.util, os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
s = importlib.util.spec_from_file_location('kcv', os.path.join(HERE, 'kc_vtables.py'))
kcv = importlib.util.module_from_spec(s)
s.loader.exec_module(kcv)

header = open(sys.argv[1]).read()
kcdir = sys.argv[2] if len(sys.argv) > 2 else '/System/Library/KernelCollections'
syms = {int(n): name for n, name in re.findall(r'X\((\d+), "([^"]+)"\)', header)}
rows = [(int(f), int(w), bytes.fromhex(b.replace('\\x', '')), what) for f, w, b, what in
        re.findall(r'Y\((\d+), (\d+), "((?:\\x[0-9a-f]{2})+)", \d+, "([^"]*)"\)', header)]
if not syms or not rows:
    raise SystemExit('no witnesses in %s' % sys.argv[1])
code = {}
for kc_file, bundle in (('SystemKernelExtensions.kc', 'com.apple.iokit.IOAcceleratorFamily2'),
                        ('BootKernelExtensions.kc', 'com.apple.iokit.IOSurface')):
    k = kcv.KC(os.path.join(kcdir, kc_file))
    for name, a in k.entry_symbols(bundle):
        if k.fo(a) is not None:
            code.setdefault(name, k.d[k.fo(a):k.fo(a) + 0x4000])
bad = 0
for f, window, need, what in rows:
    if need not in code.get(syms[f], b'')[:window]:
        bad += 1
        print('FALTA %s (%s)%s' % (what, syms[f], '' if syms[f] in code else ': no está la función'))
print('testigos: %d de %d' % (len(rows) - bad, len(rows)))
sys.exit(1 if bad else 0)
