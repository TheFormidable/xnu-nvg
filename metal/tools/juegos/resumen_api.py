#!/usr/bin/env python3
"""Tablas de la API Metal de los juegos a partir de la salida de macho_metal.py (biblioteca estándar de python3).

uso: resumen_api.py <api_metal.json> <dir de salida>

Escribe api_metal_selectores.tsv (juego:binario, selector, dueños según el SDK, dueños probables, ambiguo,
arquitecturas donde aparece)
y api_metal.md: por binario con API Metal, clases importadas, funciones C, selectores Metal y ambiguos, diferencias
entre arquitecturas y, por protocolo o clase del SDK, cuántos de sus selectores usa. Un selector que declaran varios
tipos va al dueño probable: primero los tipos que el binario importa o nombra en sus cadenas; si no hay, los de la API
Metal clásica (MTL* sin MTL4, CAMetal*), que es la que usan los dos juegos (no importan MTL4*, MTK*, MPS* ni MTLFX*),
y entre ellos antes los que no son MTLIndirect* ni MTLIO* (que repiten selectores del codificador y la cola); solo si
no queda ninguno, todos.
"""
import collections
import json
import os
import sys


def probables(duenos, vistos):
    t = [d for d in duenos if d.split(':')[1] in vistos]
    if t:
        return t
    t = [d for d in duenos if d.split(':')[1].startswith(('MTL', 'CAMetal'))
         and not d.split(':')[1].startswith(('MTL4', 'MTLFX', 'MTLTensor'))]
    t2 = [d for d in t if not d.split(':')[1].startswith(('MTLIndirect', 'MTLIO'))]
    return t2 or t or duenos


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    api = json.load(open(sys.argv[1]))
    sal = sys.argv[2]
    filas, md = [], ['# API Metal de los binarios de los juegos\n',
                     'Salida de `macho_metal.py` (selectores de `__objc_selrefs` resueltos) cruzada con el mapa del SDK '
                     '(`sdk_metal_map.py`). Ambiguo: el selector también lo declara un framework que no es Metal.\n']
    for bin_, archs in sorted(api.items()):
        u = {}
        for arch, r in archs.items():
            for k in ('selectores_metal', 'selectores_ambiguos'):
                for s, d in r[k].items():
                    e = u.setdefault(s, {'duenos': d, 'ambiguo': k == 'selectores_ambiguos', 'archs': []})
                    e['archs'].append(arch)
        r0 = archs.get('x86_64') or next(iter(archs.values()))
        vistos = set(r0['clases_importadas']) | set(r0['cadenas_tipo_metal'])
        for s, e in sorted(u.items()):
            e['probables'] = probables(e['duenos'], vistos)
            filas.append((bin_, s, ','.join(e['duenos']), ','.join(e['probables']), 'sí' if e['ambiguo'] else 'no',
                          ','.join(sorted(e['archs']))))
        if not any(not e['ambiguo'] for e in u.values()) and not r0['clases_importadas'] and not r0['funciones_c']:
            md.append(f'- `{bin_}`: sin API Metal (ninguna clase, función C ni selector solo de Metal; '
                      f'{len(u)} selectores ambiguos).\n')
            continue
        md.append(f'\n## {bin_}\n')
        for arch, r in sorted(archs.items()):
            md.append(f"- {arch}: {r['selrefs_distintos']} selectores referenciados (sin resolver "
                      f"{r['selrefs_sin_resolver']}), {len(r['selectores_metal'])} Metal + "
                      f"{len(r['selectores_ambiguos'])} ambiguos; {len(r['clases_importadas'])} clases importadas; "
                      f"funciones C {', '.join(r['funciones_c']) or 'ninguna'}\n")
        a = {k: set(v['selectores_metal']) for k, v in archs.items()}
        if len(a) == 2:
            x, y = sorted(a)
            md.append(f'- solo {x}: {", ".join(sorted(a[x] - a[y])) or "nada"}; solo {y}: '
                      f'{", ".join(sorted(a[y] - a[x])) or "nada"}\n')
        md.append(f"- clases importadas: {', '.join(r0['clases_importadas'])}\n")
        if r0['cadenas_tipo_metal']:
            md.append(f"- nombres de tipo Metal en cadenas (NSClassFromString, @protocol): "
                      f"{', '.join(r0['cadenas_tipo_metal'])}\n")
        if r0['methname_metal_no_referenciados']:
            md.append(f"- {len(r0['methname_metal_no_referenciados'])} nombres de método Metal en __objc_methname que "
                      "no están en __objc_selrefs (métodos que el binario implementa en clases propias que adoptan "
                      "protocolos Metal, no llamadas)\n")
        por = collections.Counter()
        for s, e in u.items():
            if not e['ambiguo']:
                for d in e['probables']:
                    por[d] += 1
        md.append('\n| protocolo/clase del SDK (dueño probable) | selectores no ambiguos que usa |\n|---|---|\n')
        for d, n in por.most_common():
            md.append(f'| {d} | {n} |\n')
    with open(os.path.join(sal, 'api_metal_selectores.tsv'), 'w') as f:
        f.write('binario\tselector\tduenos_sdk\tduenos_probables\tambiguo\tarquitecturas\n')
        for x in filas:
            f.write('\t'.join(x) + '\n')
    open(os.path.join(sal, 'api_metal.md'), 'w').write(''.join(md))
    print(len(filas), 'filas')


if __name__ == '__main__':
    main()
