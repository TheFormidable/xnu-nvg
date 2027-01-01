#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""check_witness.py witness_<build>.h [KCDIR | KDK_ROOT]

Runs the kext's raw-offset witness check (nvga_witness_missing) offline, against the kernel collections of any macOS,
or against an unpacked Kernel Debug Kit (the directory that holds System/Library/Extensions; runs on Linux too):
every row's bytes must be inside its function's window. Reads only. Exit 1 when a row is missing. A kit's binaries are
not linked yet, so a row with a call or a far address in its bytes can only be settled against the collections.
"""
import importlib.util, os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))


def load(name):
    s = importlib.util.spec_from_file_location(name, os.path.join(HERE, name + '.py'))
    m = importlib.util.module_from_spec(s)
    s.loader.exec_module(m)
    return m


def from_kdk(root):
    """{symbol: bytes from its start} of the kit's two families."""
    km, out = load('kdk_macho'), {}
    for kext in ('IOAcceleratorFamily2', 'IOSurface'):
        m = km.MachO(os.path.join(root, 'System/Library/Extensions/%s.kext/Contents/MacOS/%s' % (kext, kext)))
        for name, addr, _ in m.symbols:
            for _, vm, _, fo, fs in m.segs:
                if vm <= addr < vm + fs:
                    at = fo + addr - vm
                    out.setdefault(name, m.d[at:min(at + 0x4000, fo + fs)])
    return out


def from_collections(kcdir):
    kcv, out = load('kc_vtables'), {}
    for kc_file, bundle in (('SystemKernelExtensions.kc', 'com.apple.iokit.IOAcceleratorFamily2'),
                            ('BootKernelExtensions.kc', 'com.apple.iokit.IOSurface')):
        k = kcv.KC(os.path.join(kcdir, kc_file))
        for name, a in k.entry_symbols(bundle):
            if k.fo(a) is not None:
                out.setdefault(name, k.d[k.fo(a):k.fo(a) + 0x4000])
    return out


header = open(sys.argv[1]).read()
kcdir = sys.argv[2] if len(sys.argv) > 2 else '/System/Library/KernelCollections'
syms = {int(n): name for n, name in re.findall(r'X\((\d+), "([^"]+)"\)', header)}
rows = [(int(f), int(w), bytes.fromhex(b.replace('\\x', '')), what) for f, w, b, what in
        re.findall(r'Y\((\d+), (\d+), "((?:\\x[0-9a-f]{2})+)", \d+, "([^"]*)"\)', header)]
if not syms or not rows:
    raise SystemExit('no witnesses in %s' % sys.argv[1])
code = (from_kdk if os.path.isdir(os.path.join(kcdir, 'System/Library/Extensions')) else from_collections)(kcdir)
bad = 0
for f, window, need, what in rows:
    if need not in code.get(syms[f], b'')[:window]:
        bad += 1
        print('FALTA %s (%s)%s' % (what, syms[f], '' if syms[f] in code else ': no está la función'))
print('testigos: %d de %d' % (len(rows) - bad, len(rows)))
sys.exit(1 if bad else 0)
