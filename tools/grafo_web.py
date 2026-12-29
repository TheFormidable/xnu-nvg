#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# grafo_web.py: resume graphify-out/graph.json para el mapa interactivo de la web.
# Solo código: sin documentos ni comentarios, sin k1-results. Uso: tools/grafo_web.py site/grafo-datos.json
import collections, json, re, sys

g = json.load(open('graphify-out/graph.json'))
SKIP = ('k1-results/', '.github/', 'site/')
BAD = re.compile(r'/Users/|/home/|@[\w-]+\.\w|nullmoth', re.I)
nodes = [n for n in g['nodes'] if n.get('file_type') == 'code' and n.get('source_file')
         and not n['source_file'].startswith(SKIP) and not BAD.search(n['label'] + n['source_file'])]
size = collections.Counter('/'.join(n['source_file'].split('/')[:-1][:2]) for n in nodes)

def module(path):
    d = '/'.join(path.split('/')[:-1][:2])
    if size[d] < 60:
        d = d.split('/')[0]
    return d or 'raíz'

mods, files, syms, mi, fi, si = [], [], [], {}, {}, {}
for n in sorted(nodes, key=lambda n: n['source_file']):
    f = n['source_file']
    m = module(f)
    if m not in mi:
        mi[m] = len(mods); mods.append(m)
    if f not in fi:
        fi[f] = len(files); files.append([f, mi[m]])
    line = re.match(r'L(\d+)', n.get('source_location') or '')
    si[n['id']] = len(syms)
    syms.append([n['label'][:60], fi[f], int(line[1]) if line else 1])
links = [[si[e['source']], si[e['target']]] for e in g.get('links', g.get('edges', []))
         if e['source'] in si and e['target'] in si and e['source'] != e['target']]
json.dump({'commit': (g.get('built_at_commit') or '')[:40], 'modules': mods, 'files': files,
           'symbols': syms, 'links': links}, open(sys.argv[1], 'w'), ensure_ascii=False, separators=(',', ':'))
print(f'grafo_web: {len(mods)} módulos, {len(files)} ficheros, {len(syms)} símbolos, {len(links)} enlaces')
