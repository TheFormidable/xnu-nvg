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

usage: derive_resolved.py [--no-lower] <lowerdump capture dir>[,...] <driver capture dir>[,...] [rules.json]
  (comma lists are paired in order: pb2's hook-a is both, n9 + n7g are a pair)
  --no-lower: rules for air2nvvm's GLVC, which Lower never touched (resolve_layout.py uses these)
  --c-rules <file>: also write them for interpose/layout_resolve.h (NVG_AIR2NVVM_RULES)
"""
import collections
import glob
import json
import os
import re
import sys

import struct

import glvc
import glvc_splice as G

W = G.RESOLVED + (31,)


def layout_fp(lay):
    """FNV-1a 64 of a pipeline layout: for every (set, binding) in order whose first 36 words are not all zero, the set,
    the binding and those 36 words (u32 little endian). layout_resolve.h computes the same from the ICD's entries."""
    h = 0xcbf29ce484222325
    for (s, b) in sorted(lay):
        e = lay[(s, b)][:36]
        if not any(e):
            continue
        for x in struct.pack('<II36I', s, b, *e):
            h = ((h ^ x) * 0x100000001b3) & 0xffffffffffffffff
    return h


def samples(lowdirs, drvdirs, lower=True):
    """lowdirs, drvdirs: comma lists of the same length, paired in order (each pair is searched as below)"""
    lows, drvs = lowdirs.split(','), drvdirs.split(',')
    if len(lows) != len(drvs):
        raise SystemExit('derive_resolved: as many Lower dump dirs as driver capture dirs')
    for lowdir, drvdir in zip(lows, drvs):
        yield from samples1(lowdir, drvdir, lower)


def samples1(lowdir, drvdir, lower=True):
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


def stage_words(model):
    """the layout entry's words for the record's own stage: the descriptor kind (word 1 + stage) and the constant-bank
    slot (word 15 + stage), stages in the order vertex, tess control, tess eval, geometry, fragment, compute, which is
    the execution model's number. MetalTest gives every binding all stages, so its six words are equal; pb2's tex.comp
    (compute only) has ffffffff in words 1..5 and 0 in 15..19, which is how the stage order shows."""
    return (1 + model, 15 + model) if model <= 5 else (1, 15)


def context(model, rec, lower_word, entry=None):
    """the record's context; the descriptor kind is the binding's layout word for this stage (stage_words: 1 inline in
    the constant bank, 0x31/0x32 behind the per-set table, 0x30 and 4 heap or image kinds)"""
    s = rec[21]
    kind = 'set2' if s == 2 else 'push' if s == 0xffffffff else 'set'
    return (rec[2] & 0xffff, model, kind, rec[2] >> 16, rec[1], None if lower_word is None else lower_word != 0,
            entry[stage_words(model)[0]] if entry else None)


def derive(lowdir, drvdir, lower=True):
    """lower=False: rules for a GLVC that never went through Lower (air2nvvm's): no 'keep', no Lower context; every
    resolved word comes from a constant, the layout or the record's unresolved words"""
    obs = collections.defaultdict(list)
    n = 0
    fps = collections.defaultdict(set)   # model -> fingerprints of the layouts the rules were derived from
    for name, model, lay, ra, rb in samples(lowdir, drvdir, lower):
        n += 1
        fps[model].add(layout_fp(lay))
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
        model = key[1]
        order = list(stage_words(model)) + [j for j in range(36) if j not in stage_words(model)]  # the stage's own first
        r = next((('layout', j) for j in order if all(e and e[j] == b for _, b, e, _ in vals)), None)
        if not r:
            r = next((('layout+', j, c) for j in order for c in [{b - e[j] for _, b, e, _ in vals if e}]
                      if all(e for _, _, e, _ in vals) and len(c) == 1 for c in [c.pop()]), None)
        if not r:
            # c + bit s of a layout word (pb2 era: w28 of a texture inline in the bank is 2 or 3 with bit 2 of its slot,
            # which in MetalTest's fixed layout is also the binding's parity)
            r = next((('bit', j, sh, c) for j in order for sh in range(16)
                      for c in [{b - ((e[j] >> sh) & 1) for _, b, e, _ in vals if e}]
                      if all(e for _, _, e, _ in vals) and len(c) == 1 for c in [c.pop()]
                      if len({(e[j] >> sh) & 1 for _, _, e, _ in vals}) == 2), None)
        if not r:
            for m in range(66):
                if m in W:
                    continue  # only the record's own unresolved words, which air2nvvm's record has too
                ds = {b - x[m] for _, b, _, x in vals}
                if len(ds) == 1:
                    r = ('recword', m, ds.pop())
                    break
        rules[(key, k)] = r or ('?', sorted(dv))
    derive.layouts = {m: sorted(v) for m, v in fps.items()}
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
    for (key, k), r in sorted(rules.items(), key=lambda t: (t[0][0][:6], -1 if t[0][0][6] is None else t[0][0][6], t[0][1])):
        if r[0] != 'keep':
            cls, model, kind, flags, w1, nz, dk = key
            print(f'  class 0x{cls:04x} model {model} {kind:4} flags 0x{flags:x} w1 {w1} '
                  f'{"" if nz is None else "lower!=0 " if nz else "lower=0 "}'
                  f'desc {"-" if dk is None else hex(dk)} '
                  f'w{k}: {r[0]} {" ".join(hex(v) if isinstance(v, int) else str(v) for v in r[1:])} ({len(obs[(key, k)])})')
    for m, v in sorted(derive.layouts.items()):
        print(f'  layouts of model {m}: {" ".join("%016x" % x for x in v)}')
    if len(a) > 2:
        json.dump({'layouts': {str(m): ['%016x' % x for x in v] for m, v in derive.layouts.items()},
                   'rules': [{'class': key[0], 'model': key[1], 'kind': key[2], 'flags': key[3], 'w1': key[4],
                              'lower_nonzero': key[5], 'desc': key[6], 'word': k, 'rule': list(r)}
                             for (key, k), r in rules.items()]}, open(a[2], 'w'), indent=1)
    if crules:
        kinds = {'set': 0, 'set2': 1, 'push': 2}
        with open(crules, 'w') as f:
            f.write('# derive_resolved.py --no-lower --c-rules: interpose/layout_resolve.h rules from %d compiles\n'
                    '# class model kind flags w1 desc word rule a b [c]\n'
                    '# layout <model> <fp>: the rules hold for these pipeline layouts only (layout_fp); another layout is\n'
                    '# refused, since pb2 showed constants (w41, w44) that are properties of the layout\n' % n)
            for m, v in sorted(derive.layouts.items()):
                for x in v:
                    f.write(f'#layout {m} {x:016x}\n')
            for (key, k), r in sorted(rules.items(), key=lambda t: (t[0][0][:5], str(t[0][0][6]), t[0][1])):
                if r[0] in ('?', 'keep'):
                    continue
                cls, model, kind, flags, w1, _, dk = key
                args = ' '.join('%x' % (v & 0xffffffff) for v in r[1:])
                f.write(f'{cls:x} {model} {kinds[kind]} {flags:x} {w1} {0xffffffff if dk is None else dk:x} {k} {r[0]} {args}\n')


if __name__ == '__main__':
    main()
