#!/usr/bin/env python3
"""The bundle's measured layouts are self-consistent: for every metal/frontal/{compute,graphics}-layout[-tess] directory, the
FNV fingerprint of each layout dump (layout.txt, vertex.txt, fragment.txt, tese.txt) is the one rules.txt's "#layout <model> <fp>" line names for
the dump's models (compute: 5; vertex/fragment: 0, 4, and 1, 2 where the rules have them), because layout_resolve.h refuses
a layout whose fingerprint is not listed. usage: check_layout_data.py <metal/frontal>"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from derive_resolved import layout_fp  # noqa: E402


def fp_of(path):
    t = open(path).read()
    lay = {(int(a), int(b)): [int(x, 16) for x in c.split()]
           for a, b, c in re.findall(r'layout set (\d+) binding (\d+): ([0-9a-f ]+)', t)}
    return layout_fp(lay), len(lay)


def main(root):
    bad = 0
    for d in sorted(os.listdir(root)):
        if not re.fullmatch(r'(compute|graphics)-layout(-tess)?', d):
            continue
        rules = open(os.path.join(root, d, 'rules.txt')).read()
        fps = {}
        for m, fp in re.findall(r'^#layout (\d+) ([0-9a-f]+)', rules, re.M):
            fps.setdefault(int(m), set()).add(int(fp, 16))
        for name, models in (('layout.txt', (5,)), ('vertex.txt', (0, 1, 2)), ('fragment.txt', (4,)), ('tese.txt', (2,))):
            p = os.path.join(root, d, name)
            if not os.path.exists(p):
                continue
            fp, n = fp_of(p)
            for m in models:
                if m not in fps:
                    continue   # no rules for that model in this directory
                ok = fp in fps[m]
                bad += not ok
                print(f"{'ok  ' if ok else 'BAD '}{d}/{name}: {n} bindings, fp {fp:016x}, model {m} rules name {sorted('%016x' % x for x in fps[m])}")
    print('LAYOUT_DATA FAIL' if bad else 'LAYOUT_DATA PASS')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1]))
