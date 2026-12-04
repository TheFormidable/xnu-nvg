#!/usr/bin/env python3
"""The resolved record words of an air2nvvm GLVC computed from the pipeline layout alone, with the rules that
derive_resolved.py --no-lower found (results/620.70.06-sm120/resolved-rules-n9-nolower.json): the path without SPIR-V, where no driver
GLVC exists to copy them from (glvc_splice.resolve_records).

The rules are derive_resolved.py --no-lower's: air2nvvm's GLVC never goes through Lower, so every resolved word comes
from a constant of its context, its binding's layout entry or the record's own unresolved words. A bound record whose
context has no rule, or whose rule is open ('?'), is an error: nothing is guessed.
Unbound records (threadgroup arrays) take a rule when their context has one and otherwise keep their words.
Composite member counts and array lengths (w26 of w1 1/2) stay air2nvvm's, as in the splice.

usage: resolve_layout.py <ours.glvc> <lower.txt with the layout> <model> <rules.json> <out.glvc>
       resolve_layout.py --check <payload dir> <map> <driver capture dir> <lowerdump capture dir> <rules.json>
  --check compares (driver capture dirs comma-separated), for every map entry whose shader is in both captures, the words computed here with the words
  the splice copies from the driver's GLVC.
"""
import glob
import json
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import glvc  # noqa: E402
import glvc_splice as G  # noqa: E402
from derive_resolved import W, context, layout_fp  # noqa: E402


class Rules(dict):
    layouts = {}   # model -> fingerprints of the layouts the rules were derived from (empty: not checked)


def load_rules(path):
    j = json.load(open(path))
    rs = Rules({((r['class'], r['model'], r['kind'], r['flags'], r['w1'], r['lower_nonzero'], r['desc']), r['word']):
                r['rule'] for r in (j['rules'] if isinstance(j, dict) else j)})
    rs.layouts = {int(m): {int(x, 16) for x in v} for m, v in j.get('layouts', {}).items()} if isinstance(j, dict) else {}
    return rs


def parse_layout(text):
    return {(int(a), int(b)): [int(x, 16) for x in c.split()]
            for a, b, c in re.findall(r'layout set (\d+) binding (\d+): ([0-9a-f ]+)', text)}


def apply_rule(rule, own, entry, rec):
    k = rule[0]
    if k == 'keep':
        return own
    if k == 'const':
        return rule[1]
    if k == 'layout':
        return entry[rule[1]]
    if k == 'layout+':
        return (entry[rule[1]] + rule[2]) & 0xffffffff
    if k == 'recword':
        return (rec[rule[1]] + rule[2]) & 0xffffffff
    if k == 'bit':
        return (rule[3] + ((entry[rule[1]] >> rule[2]) & 1)) & 0xffffffff
    raise KeyError(f'open rule {rule}')


def bound(w):
    return w[2] & 0xffff in (G.CLS_PUSH, G.CLS_PUSH_MEMBER) or (w[12] != G.FF and w[21] != G.FF)


def resolve_records(tables, n_type, layout, model, rules):
    rs = G._records(tables)
    errors, set_ = [], 0
    fps = getattr(rules, 'layouts', {}).get(model)
    if fps and layout_fp(layout) not in fps:
        return tables, 0, [f'pipeline layout {layout_fp(layout):016x} (model {model}) is not one the rules were derived from']
    for i, w in enumerate(rs[:n_type]):
        b = bound(w)
        e = layout.get((w[21], w[12])) if w[21] != G.FF else None
        if w[21] != G.FF and e is None:
            errors.append(f'record {i}: set {w[21]} binding {w[12]} is not in the layout')
            continue
        new = list(w)
        for k in W:
            if k == 26 and w[1] in (1, 2):
                continue
            r = rules.get((context(model, w, None, e), k))
            if r is None and not b:
                continue  # an unbound record (threadgroup array, plain variable) without a rule keeps its word
            if r is None:
                errors.append(f'record {i} class 0x{w[2] & 0xffff:x} set {w[21]:x} binding {w[12]:x} w{k}: no rule '
                              f'for context {context(model, w, None, e)}')
                continue
            try:
                new[k] = apply_rule(r, w[k], e, w)
            except KeyError as x:
                errors.append(f'record {i} class 0x{w[2] & 0xffff:x} w{k}: {x}')
        set_ += sum(a != b for a, b in zip(w, new))
        rs[i] = new
    out = b'\0' + b''.join(struct.pack('<66I', *w) for w in rs) + tables[1 + 264 * len(rs):]
    return out, set_, errors


def check(payload, mapf, drvdir, lowdir, rules):
    lay_by_size, lay_by_kind = {}, {}
    for lt in sorted(glob.glob(os.path.join(lowdir, '*.lower.txt'))):
        t = open(lt).read()
        m = int(os.path.basename(lt).split('-')[1])
        lay = parse_layout(t)
        lay_by_size.setdefault((int(re.search(r'in\+0x008 = (0x[0-9a-f]+)', t).group(1), 16), m), lay)
        lay_by_kind.setdefault(m == 5, []).append(lay)
    # a shader the Lower dump does not have takes the pipeline layout of its kind when the dump has only one
    # (MetalTest: one layout for every graphics pipeline, one for every compute pipeline)
    for k, ls in list(lay_by_kind.items()):
        lay_by_kind[k] = ls[0] if all(x == ls[0] for x in ls) else None
    entries = []
    for line in open(mapf):
        p = line.split('#')[0].split()
        if len(p) == 3 and p[1].startswith('fnv:'):
            entries.append((int(p[0]), p[1][4:], os.path.join(payload, os.path.basename(p[2]))))
    drv = {}
    for d in drvdir.split(','):
        for st in sorted(glob.glob(os.path.join(d, '*.state.txt'))):
            t = open(st).read()
            drv.setdefault(re.search(r'spirv_fnv1a ([0-9a-f]+)', t).group(1), (st[:-10], int(re.search(r'spirv_bytes (\d+)', t).group(1))))
    tot = bad = n = 0
    for model, fnv, path in entries:
        if fnv not in drv or not os.path.exists(path):
            continue
        base, size = drv[fnv]
        lay, how = lay_by_size.get((size, model)), ''
        if lay is None:
            lay, how = lay_by_kind.get(model == 5), ' (layout of its pipeline kind)'
        if lay is None:
            continue
        o, d = glvc.split(open(path, 'rb').read()), glvc.split(open(base + '.icd.glvc', 'rb').read())
        n += 1
        try:
            want, _ = G.resolve_records(o['tables'], o['info']['entry_points'], d['tables'], d['info']['entry_points'])
        except ValueError as x:
            print(f'{os.path.basename(path)}: splice refuses it ({x})')
            continue
        got, _, errs = resolve_records(o['tables'], o['info']['entry_points'], lay, model, rules)
        rw, rg = G._records(want), G._records(got)
        diffs = [(i, k, a[k], b[k]) for i, (a, b) in enumerate(zip(rw, rg)) for k in W if a[k] != b[k]]
        tot += 1
        bad += bool(diffs or errs)
        print(f'{os.path.basename(path)} (model {model}, {os.path.basename(base)}{how}): '
              f'{"same words as the splice" if not diffs and not errs else f"{len(diffs)} words differ, {len(errs)} errors"}')
        for i, k, a, b in diffs[:8]:
            print(f'    record {i} class 0x{rw[i][2] & 0xffff:x} w{k}: splice 0x{a:x}, layout 0x{b:x}')
        for x in errs[:4]:
            print('    ' + x)
    print(f'{tot} shaders checked, {tot - bad} identical to the splice')


def main():
    a = sys.argv[1:]
    if a and a[0] == '--check' and len(a) == 6:
        return check(a[1], a[2], a[3], a[4], load_rules(a[5]))
    if len(a) != 5:
        raise SystemExit(__doc__)
    o = glvc.split(open(a[0], 'rb').read())
    tables, n, errs = resolve_records(o['tables'], o['info']['entry_points'], parse_layout(open(a[1]).read()),
                                      int(a[2]), load_rules(a[3]))
    if errs:
        raise SystemExit('\n'.join(errs))
    open(a[4], 'wb').write(o['hdr'] + o['yaml'] + tables + o['bc'])
    print(f'{n} words set from the layout')


if __name__ == '__main__':
    main()
