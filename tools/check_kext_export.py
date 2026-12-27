#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""check_kext_export.py KEXT_BINARY...   no undefined symbol of a kext may be one Apple defines but does not export.

kmutil libraries lists such a symbol as found, and only building the collection refuses it («Failed to bind», the
27-dic install). Reads this Mac's boot and system kernel collections; no root."""
import collections
import importlib.util
import os
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def main():
    s = importlib.util.spec_from_file_location('kcv', os.path.join(HERE, '..', 'kernel', 'accel', 'tools', 'kc_vtables.py'))
    kcv = importlib.util.module_from_spec(s)
    s.loader.exec_module(kcv)
    defined, exported = set(), set()
    for name in ('BootKernelExtensions.kc', 'SystemKernelExtensions.kc'):
        k = kcv.KC('/System/Library/KernelCollections/' + name)
        for bundle, _, _ in k.entries:
            defined |= {n for n, _ in k.entry_symbols(bundle)}
            exported |= {n for n, _ in k.entry_symbols(bundle, exported=True)}
    bad = 0
    for path in sys.argv[1:]:
        und = subprocess.check_output(['nm', '-u', path]).decode().split()
        miss = sorted(u for u in und if u in defined and u not in exported)
        if miss:
            bad = 1
            print('KEXT_EXPORT FAIL %s: not exported by Apple: %s' % (os.path.basename(path), ' '.join(miss)))
        else:
            print('KEXT_EXPORT PASS %s' % os.path.basename(path))
    return bad


if __name__ == '__main__':
    sys.exit(main())
