#!/usr/bin/env python3
"""Rules for the resolved record words (glvc_splice.RESOLVED and threadgroup w31) from the pipeline layout, without the
driver's GLVC: the step towards a GLVC contract that does not need the ICD to have lowered SPIR-V.

Input: a capture made with NVG_AIR2NVVM_LOWERDUMP=1 (N-*.lower.txt: the descriptor layout Lower was given, entries of
36 u32; N-*.lower.glvc: the GLVC right after Lower) and a capture with the driver's own compile requests
(N-*.icd.glvc, N-*.state.txt), matched by SPIR-V size and record count. For every (record class, execution model,
set kind, flag half of w2, w1, word was nonzero after Lower) and resolved word, the rule is the first that explains
every observation: keep (Lower's value), const, layout[j] (word j of the binding's layout entry), recword (a word of
the same record + constant), or '?' with the values seen.

usage: derive_resolved.py <lowerdump capture dir> <driver capture dir> [rules.json]
"""
import collections
import glob
import json
import os
import re
import sys

import glvc
import glvc_splice as G

W = G.RESOLVED + (31,)


def samples(lowdir, drvdir):
    by_size = {}
    for st in glob.glob(os.path.join(drvdir, '*.state.txt')):
        t = open(st).read()
        by_size.setdefault(int(re.search(r'spirv_bytes (\d+)', t).group(1)), []).append(st[:-10])
    for lt in sorted(glob.glob(os.path.join(lowdir, '*.lower.txt'))):
        t = open(lt).read()
        sz = int(re.search(r'in\+0x008 = (0x[0-9a-f]+)', t).group(1), 16)
        lg = lt[:-4] + '.glvc'
        if not os.path.exists(lg) or sz not in by_size:
            continue
        lay = {(int(a), int(b)): [int(x, 16) for x in c.split()]
               for a, b, c in re.findall(r'layout set (\d+) binding (\d+): ([0-9a-f ]+)', t)}
        ra = G._records(glvc.split(open(lg, 'rb').read())['tables'])
        for c in by_size[sz]:
            rb = G._records(glvc.split(open(c + '.icd.glvc', 'rb').read())['tables'])
            if len(ra) == len(rb):
                yield os.path.basename(lt)[:10], int(os.path.basename(lt).split('-')[1]), lay, ra, rb
                break


def context(model, rec, lower_word):
    s = rec[21]
    kind = 'set2' if s == 2 else 'push' if s == 0xffffffff else 'set'
    return (rec[2] & 0xffff, model, kind, rec[2] >> 16, rec[1], lower_word != 0)


def derive(lowdir, drvdir):
    obs = collections.defaultdict(list)
    n = 0
    for name, model, lay, ra, rb in samples(lowdir, drvdir):
        n += 1
        for x, y in zip(ra, rb):
            e = lay.get((y[21], y[12]))
            for k in W:
                obs[(context(model, y, x[k]), k)].append((x[k], y[k], e, x))
    rules = {}
    for (key, k), vals in obs.items():
        if all(a == b for a, b, _, _ in vals):
            rules[(key, k)] = ('keep',)
            continue
        dv = {b for _, b, _, _ in vals}
        if len(dv) == 1:
            rules[(key, k)] = ('const', dv.pop())
            continue
        r = next((('layout', j) for j in range(36) if all(e and e[j] == b for _, b, e, _ in vals)), None)
        if not r:
            for m in range(66):
                ds = {b - x[m] for _, b, _, x in vals}
                if len(ds) == 1:
                    r = ('recword', m, ds.pop())
                    break
        rules[(key, k)] = r or ('?', sorted(dv))
    return n, rules, obs


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    n, rules, obs = derive(sys.argv[1], sys.argv[2])
    open_ = [(k, r) for k, r in rules.items() if r[0] == '?']
    print(f'{n} compiles, {len(rules)} (context, word) pairs, {len(rules) - len(open_)} explained, {len(open_)} open')
    for (key, k), r in sorted(rules.items(), key=lambda t: (t[0][0], t[0][1])):
        if r[0] != 'keep':
            cls, model, kind, flags, w1, nz = key
            print(f'  class 0x{cls:04x} model {model} {kind:4} flags 0x{flags:x} w1 {w1} lower{"!=0" if nz else "=0"} '
                  f'w{k}: {r[0]} {" ".join(hex(v) if isinstance(v, int) else str(v) for v in r[1:])} ({len(obs[(key, k)])})')
    if len(sys.argv) > 3:
        json.dump([{'class': key[0], 'model': key[1], 'kind': key[2], 'flags': key[3], 'w1': key[4], 'lower_nonzero': key[5],
                    'word': k, 'rule': list(r)} for (key, k), r in rules.items()], open(sys.argv[3], 'w'), indent=1)


if __name__ == '__main__':
    main()
