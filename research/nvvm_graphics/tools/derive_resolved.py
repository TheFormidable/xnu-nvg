#!/usr/bin/env python3
"""Rules for the resolved record words (glvc_splice.RESOLVED and threadgroup w31) from the pipeline layout, without the
driver's GLVC: the step towards a GLVC contract that does not need the ICD to have lowered SPIR-V.

Input: a capture made with NVG_AIR2NVVM_LOWERDUMP=1 (N-*.lower.txt: the descriptor layout Lower was given, entries of
36 u32; N-*.lower.glvc: the GLVC right after Lower) and a capture with the driver's own compile requests
(N-*.icd.glvc, N-*.state.txt), matched by SPIR-V size and record count. For every (record class, execution model,
set kind, flag half of w2, w1, word was nonzero after Lower) and resolved word, the rule is the first that explains
every observation: keep (Lower's value), const, layout[j] (word j of the binding's layout entry), layout+ (that word
plus a constant), recword (an unresolved word of the same record + constant), or '?' with the values seen. The
context includes the binding's descriptor kind from the layout entry (word 1).

usage: derive_resolved.py [--no-lower] <lowerdump capture dir> <driver capture dir> [rules.json]
  --no-lower: rules for air2nvvm's GLVC, which Lower never touched (resolve_layout.py uses these)
  --c-rules <file>: also write them for interpose/layout_resolve.h (NVG_AIR2NVVM_RULES)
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


def samples(lowdir, drvdir, lower=True):
    """(name, model, layout, Lower's records, driver's records). With lower, each Lower dump is paired with a driver
    compile of the same SPIR-V size, model and record count; without, every driver compile takes the layout of a
    Lower dump of the same SPIR-V size and model (only the layout is used)."""
    drv = {}
    for st in sorted(glob.glob(os.path.join(drvdir, '*.state.txt'))):
        t = open(st).read()
        key = (int(re.search(r'spirv_bytes (\d+)', t).group(1)), int(re.search(r'^model (\d+)', t, re.M).group(1)))
        drv.setdefault(key, []).append(st[:-10])
    low = {}
    for lt in sorted(glob.glob(os.path.join(lowdir, '*.lower.txt'))):
        t = open(lt).read()
        key = (int(re.search(r'in\+0x008 = (0x[0-9a-f]+)', t).group(1), 16), int(os.path.basename(lt).split('-')[1]))
        lay = {(int(a), int(b)): [int(x, 16) for x in c.split()]
               for a, b, c in re.findall(r'layout set (\d+) binding (\d+): ([0-9a-f ]+)', t)}
        if os.path.exists(lt[:-4] + '.glvc'):
            low.setdefault(key, []).append((lt, lay))
    recs = lambda c: G._records(glvc.split(open(c + '.icd.glvc', 'rb').read())['tables'])
    if not lower:
        for key, cs in sorted(drv.items()):
            if key in low:
                for c in cs:
                    yield os.path.basename(c)[:10], key[1], low[key][0][1], None, recs(c)
        return
    for key, ls in sorted(low.items()):
        for lt, lay in ls:
            ra = G._records(glvc.split(open(lt[:-4] + '.glvc', 'rb').read())['tables'])
            for c in drv.get(key, []):
                rb = recs(c)
                if len(ra) == len(rb):
                    yield os.path.basename(lt)[:10], key[1], lay, ra, rb
                    break


def context(model, rec, lower_word, entry=None):
    """the record's context; entry[1] is the binding's descriptor kind in the layout (1 inline in the constant bank,
    0x31/0x32 behind the per-set table, 0x30 and 4 in the set-2 heap; the same in all six stage words seen so far)"""
    s = rec[21]
    kind = 'set2' if s == 2 else 'push' if s == 0xffffffff else 'set'
    return (rec[2] & 0xffff, model, kind, rec[2] >> 16, rec[1], None if lower_word is None else lower_word != 0,
            entry[1] if entry else None)


def derive(lowdir, drvdir, lower=True):
    """lower=False: rules for a GLVC that never went through Lower (air2nvvm's): no 'keep', no Lower context; every
    resolved word comes from a constant, the layout or the record's unresolved words"""
    obs = collections.defaultdict(list)
    n = 0
    for name, model, lay, ra, rb in samples(lowdir, drvdir, lower):
        n += 1
        for x, y in zip(ra if lower else rb, rb):
            e = lay.get((y[21], y[12]))
            for k in W:
                obs[(context(model, y, x[k] if lower else None, e), k)].append((x[k], y[k], e, y))
    rules = {}
    for (key, k), vals in obs.items():
        if lower and all(a == b for a, b, _, _ in vals):
            rules[(key, k)] = ('keep',)
            continue
        dv = {b for _, b, _, _ in vals}
        if len(dv) == 1:
            rules[(key, k)] = ('const', dv.pop())
            continue
        r = next((('layout', j) for j in range(36) if all(e and e[j] == b for _, b, e, _ in vals)), None)
        if not r:
            r = next((('layout+', j, c) for j in range(36) for c in [{b - e[j] for _, b, e, _ in vals if e}]
                      if all(e for _, _, e, _ in vals) and len(c) == 1 for c in [c.pop()]), None)
        if not r:
            for m in range(66):
                if m in W:
                    continue  # only the record's own unresolved words, which air2nvvm's record has too
                ds = {b - x[m] for _, b, _, x in vals}
                if len(ds) == 1:
                    r = ('recword', m, ds.pop())
                    break
        rules[(key, k)] = r or ('?', sorted(dv))
    return n, rules, obs


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    argv = sys.argv[1:]
    crules = None
    if '--c-rules' in argv:
        i = argv.index('--c-rules')
        crules = argv[i + 1]
        del argv[i:i + 2]
    a = [x for x in argv if x != '--no-lower']
    n, rules, obs = derive(a[0], a[1], '--no-lower' not in sys.argv)
    open_ = [(k, r) for k, r in rules.items() if r[0] == '?']
    print(f'{n} compiles, {len(rules)} (context, word) pairs, {len(rules) - len(open_)} explained, {len(open_)} open')
    for (key, k), r in sorted(rules.items(), key=lambda t: (t[0][0], t[0][1])):
        if r[0] != 'keep':
            cls, model, kind, flags, w1, nz, dk = key
            print(f'  class 0x{cls:04x} model {model} {kind:4} flags 0x{flags:x} w1 {w1} '
                  f'{"" if nz is None else "lower!=0 " if nz else "lower=0 "}'
                  f'desc {"-" if dk is None else hex(dk)} '
                  f'w{k}: {r[0]} {" ".join(hex(v) if isinstance(v, int) else str(v) for v in r[1:])} ({len(obs[(key, k)])})')
    if len(a) > 2:
        json.dump([{'class': key[0], 'model': key[1], 'kind': key[2], 'flags': key[3], 'w1': key[4], 'lower_nonzero': key[5],
                    'desc': key[6], 'word': k, 'rule': list(r)} for (key, k), r in rules.items()], open(a[2], 'w'), indent=1)
    if crules:
        kinds = {'set': 0, 'set2': 1, 'push': 2}
        with open(crules, 'w') as f:
            f.write('# derive_resolved.py --no-lower --c-rules: interpose/layout_resolve.h rules from %d compiles\n'
                    '# class model kind flags w1 desc word rule a b\n' % n)
            for (key, k), r in sorted(rules.items(), key=lambda t: (t[0][0][:5], str(t[0][0][6]), t[0][1])):
                if r[0] in ('?', 'keep'):
                    continue
                cls, model, kind, flags, w1, _, dk = key
                args = ' '.join('%x' % (v & 0xffffffff) for v in r[1:])
                f.write(f'{cls:x} {model} {kinds[kind]} {flags:x} {w1} {0xffffffff if dk is None else dk:x} {k} {r[0]} {args}\n')


if __name__ == '__main__':
    main()
