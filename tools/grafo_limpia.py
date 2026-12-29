#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# grafo_limpia.py: quita de graphify-out/graph.json las llamadas deducidas que no pueden existir:
# entre lenguajes distintos, o a una función static de otro .c/.m/.cpp que no se incluye.
import json, os, re
P = 'graphify-out/graph.json'
g = json.load(open(P))
node = {x['id']: x for x in g['nodes']}
key = 'links' if 'links' in g else 'edges'
C = ('.c', '.h', '.m', '.mm', '.cpp', '.cc', '.inc', '.cu', '.metal')
cache = {}
def lines(f):
    if f not in cache:
        cache[f] = open(f, errors='ignore').read().split('\n') if os.path.isfile(f) else []
    return cache[f]
def family(f):
    return 'c' if f.endswith(C) else os.path.splitext(f)[1]
def impossible(e):
    if e.get('confidence') != 'INFERRED' or e.get('relation') not in ('calls', 'indirect_call'):
        return False
    a, b = node.get(e['source'], {}), node.get(e['target'], {})
    sf, tf = a.get('source_file') or '', b.get('source_file') or ''
    if not sf or not tf or sf == tf:
        return False
    if family(sf) != family(tf):
        return True
    m = re.match(r'L(\d+)', b.get('source_location') or '')
    if not m or not tf.endswith(('.c', '.m', '.mm', '.cpp', '.cc')):
        return False
    i = int(m[1]) - 1
    head = ' '.join(lines(tf)[max(i - 1, 0):i + 1])
    inc = re.compile(r'#\s*(include|import)\s*["<][^">]*' + re.escape(os.path.basename(tf)))
    return bool(re.search(r'\bstatic\b', head)) and not any(inc.search(l) for l in lines(sf))
before = len(g[key])
g[key] = [e for e in g[key] if not impossible(e)]
json.dump(g, open(P, 'w'))
print(f'grafo_limpia: quitadas {before - len(g[key])} llamadas imposibles de {before} enlaces')
