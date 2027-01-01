#!/usr/bin/env python3
"""Pasa cada función de cada metallib recortado por air2nvvm --classify y tabula el resultado (solo CPU).

uso: cobertura_air2nvvm.py <dir de datos> <air2nvvm> <dir de salida> [--jobs N]

<dir de datos> es el de metallibs.py (metallibs.json y metallibs/<sha256>.metallib). Por función ejecuta
  air2nvvm <metallib> --entry <función> --classify --link-auto --fc-default -o /dev/null
y lee la última línea de su salida, que es JSON: status ok -> clase "traducida"; si no, la clase es su category
(intrinsic, metadata, resource, stage, ...) y el motivo su message. El juego de cada biblioteca sale del prefijo de la
etiqueta de metallibs.py (asphalt-..., angry-...).

Escribe en <dir de salida>:
  cobertura.json   una entrada por función (juego, sha256 de la biblioteca, función, etapa, clase, motivo, intrínsecos
                   air.* y tipos de recurso cuando traduce)
  cobertura.tsv    lo mismo en columnas
  cobertura.md     recuentos por juego, etapa, clase y motivo
y en <dir de datos>/air2nvvm/ la salida completa de cada ejecución (fuera del repo).
"""
import collections
import concurrent.futures as cf
import json
import os
import re
import subprocess
import sys


def una(job):
    lib, fn, etapa, juego, sha, crudo = job
    rec = {'juego': juego, 'biblioteca': sha, 'funcion': fn, 'etapa': etapa}
    cmd = [job_bin[0], lib, '--entry', fn, '--classify', '--link-auto', '--fc-default', '-o', '/dev/null']
    try:
        p = subprocess.run(cmd, capture_output=True, text=True, timeout=300)
        out, err, code = p.stdout, p.stderr, p.returncode
    except subprocess.TimeoutExpired:
        out, err, code = '', 'timeout (300 s)', -1
    limpio = re.sub(r'[^\w.-]', '_', fn)   # fuera de la f-string: Python 3.9 no admite ahí la barra invertida
    with open(os.path.join(crudo, f'{sha[:16]}__{limpio}.txt'), 'w') as f:
        f.write(f'exit {code}\n--- stdout\n{out}\n--- stderr\n{err}\n')
    try:
        j = json.loads(out.strip().splitlines()[-1])
    except Exception:
        rec.update(clase='sin-json', motivo=(err.strip().splitlines() or [f'exit {code}'])[-1][:300])
        return rec
    if j.get('status') == 'ok':
        rec.update(clase='traducida', motivo='', etapa_air2nvvm=j.get('stage', ''),
                   intrinsecos=sorted(j.get('air_intrinsics', [])),
                   recursos=sorted(collections.Counter(r['kind'] for r in j.get('resources', [])).items()))
    else:
        rec.update(clase=j.get('category') or j.get('status', '?'), motivo=j.get('message', ''),
                   etapa_air2nvvm=j.get('stage', ''))
    return rec


job_bin = ['']


def main():
    a = sys.argv[1:]
    if len(a) < 3:
        raise SystemExit(__doc__)
    datos, job_bin[0], sal = os.path.abspath(a[0]), os.path.abspath(a[1]), os.path.abspath(a[2])
    jobs_n = int(a[a.index('--jobs') + 1]) if '--jobs' in a else 8
    crudo = os.path.join(datos, 'air2nvvm')
    os.makedirs(crudo, exist_ok=True)
    os.makedirs(sal, exist_ok=True)
    inv = json.load(open(os.path.join(datos, 'metallibs.json')))
    vistos, jobs = set(), []
    for ap in inv['apariciones']:
        if not ap['valida'] or ap['sha256'] in vistos:
            continue
        vistos.add(ap['sha256'])
        lib = os.path.join(datos, 'metallibs', ap['sha256'] + '.metallib')
        juego = ap['etiqueta'].split('-')[0]
        for f in ap['funciones']:
            jobs.append((lib, f['nombre'], f['etapa'], juego, ap['sha256'], crudo))
    with cf.ThreadPoolExecutor(jobs_n) as ex:
        res = list(ex.map(una, jobs))
    res.sort(key=lambda r: (r['juego'], r['etapa'], r['biblioteca'], r['funcion']))
    json.dump(res, open(os.path.join(sal, 'cobertura.json'), 'w'), indent=1, ensure_ascii=False)
    with open(os.path.join(sal, 'cobertura.tsv'), 'w') as t:
        t.write('juego\tbiblioteca_sha256\tfuncion\tetapa\tclase\tmotivo\tintrinsecos_air\n')
        for r in res:
            t.write(f"{r['juego']}\t{r['biblioteca']}\t{r['funcion']}\t{r['etapa']}\t{r['clase']}\t"
                    f"{r['motivo'][:300]}\t{','.join(r.get('intrinsecos', []))}\n")
    with open(os.path.join(sal, 'cobertura.md'), 'w') as s:
        s.write(f'# Cobertura de air2nvvm sobre los metallibs de los juegos\n\n{len(res)} funciones en '
                f'{len(vistos)} bibliotecas distintas. Orden: `air2nvvm <lib> --entry <f> --classify --link-auto '
                f'--fc-default -o /dev/null`.\n\n')
        s.write('| juego | etapa | clase | funciones |\n|---|---|---|---|\n')
        for (j, e, c), v in sorted(collections.Counter((r['juego'], r['etapa'], r['clase']) for r in res).items()):
            s.write(f'| {j} | {e} | {c} | {v} |\n')
        s.write('\n| juego | clase | motivo | funciones |\n|---|---|---|---|\n')
        for (j, c, m), v in sorted(collections.Counter((r['juego'], r['clase'], r['motivo'][:160]) for r in res).items(),
                                   key=lambda kv: (kv[0][0], -kv[1])):
            s.write(f"| {j} | {c} | {m.replace('|', '/') or '—'} | {v} |\n")
        intr = collections.Counter((r['juego'], i) for r in res for i in r.get('intrinsecos', []))
        if intr:
            s.write('\n| juego | intrínseco air.* (funciones traducidas que lo usan) | funciones |\n|---|---|---|\n')
            for (j, i), v in sorted(intr.items(), key=lambda kv: (kv[0][0], -kv[1], kv[0][1])):
                s.write(f'| {j} | {i} | {v} |\n')
    print(collections.Counter((r['juego'], r['clase']) for r in res))


if __name__ == '__main__':
    main()
