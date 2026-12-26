#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""compare_tables.py A.json B.json [--brief] [--strict]

NVGA-A7: compare two interoperability tables (iofam_contract.py from a build's kernel collections, kdk_contract.py from
its Kernel Debug Kit, or two builds). Reports, per class of the layer: size, superclass chain, kind, slot count and
every slot (mangled name, pure, exported, the method a pure slot stands for); per root: size, superclass, slot count
and slot names (a KC root slot the kernel left unnamed is compared by the name it was seen as); and the whole-family
lists (sizes_all, supers, private_slot_methods, link symbols).

With --strict the exit status is 1 when anything that reaches the generated header differs (classes, supers, slots,
sizes, exported flags, pure-slot names, roots, and the family_fields of iofam_fields_asm.py when both tables have
them); differences in impl_seen_in (which Apple drivers were looked at) are
reported but never fatal.
"""
import json, sys


def root_name(x):
    return x.get('name') or x.get('seen_as')


def compare(a, b, brief=False):
    out, fatal = [], 0

    def diff(kind, msg, hard=True):
        nonlocal fatal
        out.append('%s%s: %s' % ('' if hard else '(info) ', kind, msg))
        fatal += hard

    ca, cb = a['classes'], b['classes']
    for c in sorted(set(ca) | set(cb)):
        if c not in ca or c not in cb:
            diff('class', '%s only in %s' % (c, 'A' if c in ca else 'B'))
            continue
        x, y = ca[c], cb[c]
        for k in ('size', 'super_chain', 'kind', 'link_symbols'):
            if x.get(k) != y.get(k):
                diff(c, '%s %s -> %s' % (k, x.get(k), y.get(k)))
        if len(x['slots']) != len(y['slots']):
            diff(c, 'slots %d -> %d' % (len(x['slots']), len(y['slots'])))
        n = 0
        for s, t in zip(x['slots'], y['slots']):
            for k in ('name', 'pure', 'exported', 'owner', 'impl_method', 'impl_symbol', 'impl_conflict'):
                if s.get(k) != t.get(k):
                    n += 1
                    if not brief or n <= 8:
                        diff(c, 'slot %d %s %s -> %s' % (s['i'], k, s.get(k), t.get(k)))
            if s.get('impl_seen_in') != t.get('impl_seen_in'):
                diff(c, 'slot %d impl_seen_in %s -> %s' % (s['i'], s.get('impl_seen_in'), t.get('impl_seen_in')),
                     hard=False)
        if brief and n > 8:
            diff(c, '... %d slot differences in all' % n)
        if len(x['slots']) != len(y['slots']):   # slots appended at the end
            longer = x['slots'] if len(x['slots']) > len(y['slots']) else y['slots']
            for s in longer[min(len(x['slots']), len(y['slots'])):]:
                if not brief:
                    diff(c, 'slot %d only in %s: %s' % (s['i'], 'A' if longer is x['slots'] else 'B', s['name']))
    ra, rb = a['roots'], b['roots']
    for r in sorted(set(ra) | set(rb)):
        if r not in ra or r not in rb:
            diff('root', '%s only in %s' % (r, 'A' if r in ra else 'B'))
            continue
        x, y = ra[r], rb[r]
        for k in ('size', 'super', 'bundle'):
            if x.get(k) != y.get(k):
                diff(r, '%s %s -> %s' % (k, x.get(k), y.get(k)))
        if len(x['slots']) != len(y['slots']):
            diff(r, 'slots %d -> %d' % (len(x['slots']), len(y['slots'])))
        for s, t in zip(x['slots'], y['slots']):
            if root_name(s) != root_name(t):
                diff(r, 'slot %d %s -> %s' % (s['i'], root_name(s), root_name(t)))
            elif (s.get('name') is None) != (t.get('name') is None):
                diff(r, 'slot %d named %s only by a descendant in %s' %
                     (s['i'], root_name(s), 'A' if s.get('name') is None else 'B'), hard=False)
        fa = {f['name']: f for f in x.get('fields', [])}
        fb = {f['name']: f for f in y.get('fields', [])}
        if fa and fb:
            for f in sorted(set(fa) | set(fb)):
                if fa.get(f, {}).get('offset') != fb.get(f, {}).get('offset') or \
                        fa.get(f, {}).get('type') != fb.get(f, {}).get('type'):
                    diff(r, 'field %s %s -> %s' % (f, fa.get(f), fb.get(f)))
    for k in ('sizes_all', 'supers'):
        x, y = a.get(k, {}), b.get(k, {})
        for c in sorted(set(x) | set(y)):
            if x.get(c) != y.get(c):
                diff(k, '%s %s -> %s' % (c, x.get(c), y.get(c)), hard=False)
    x, y = set(a.get('private_slot_methods', [])), set(b.get('private_slot_methods', []))
    if x != y:
        diff('private_slot_methods', 'only A %s, only B %s' % (sorted(x - y), sorted(y - x)))
    # family_fields (iofam_fields_asm.py): compared when both tables have them; a missing section is not a difference
    if 'family_fields' in a and 'family_fields' in b:
        fa = {(f['class'], f['name']): f for f in a['family_fields']['fields']}
        fb = {(f['class'], f['name']): f for f in b['family_fields']['fields']}
        for k in sorted(set(fa) | set(fb)):
            x, y = fa.get(k, {}), fb.get(k, {})
            for key in ('offset', 'size', 'count', 'type'):
                if x.get(key) != y.get(key):
                    diff('family_fields', '%s.%s %s %s -> %s' % (k[0], k[1], key, x.get(key), y.get(key)))
    return out, fatal


def main():
    args = [x for x in sys.argv[1:] if not x.startswith('--')]
    if len(args) != 2:
        raise SystemExit(__doc__)
    a, b = (json.load(open(p)) for p in args)
    out, fatal = compare(a, b, '--brief' in sys.argv)
    print('A = %s (%s), B = %s (%s)' % (args[0], a.get('source', 'kc'), args[1], b.get('source', 'kc')))
    for l in out:
        print('  ' + l)
    print('%d differences that reach the header, %d informational' % (fatal, len(out) - fatal))
    if '--strict' in sys.argv and fatal:
        sys.exit(1)


if __name__ == '__main__':
    main()
