#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# refs_muertas.py: documentos que citan archivos, funciones o ramas que ya no existen. Sin IA.
# Salida: documento:línea: tipo: referencia. «borrado» estuvo en el historial (muerta segura);
# «archivo» nunca estuvo: puede ser de otro repo (referencia, NVIDIA, motores). Con clon superficial no se distingue.
import os, re, subprocess, sys
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
def git(*a):
    return subprocess.run(('git',) + a, capture_output=True, text=True).stdout.splitlines()
files = set(git('ls-files'))
dirs = {os.path.dirname(f) for f in files}
dirs |= {'/'.join(d.split('/')[:i]) for d in dirs for i in range(1, d.count('/') + 1)}
bases = {os.path.basename(f) for f in files}
heads = {l.split('refs/heads/')[1] for l in git('ls-remote', '--heads', 'origin')}
words = set()
for f in files:
    if not f.endswith(('.md', '.txt', '.log', '.glvc', '.bin', '.png')) and os.path.isfile(f):
        words |= set(re.findall(r'[A-Za-z_]\w+', open(f, errors='ignore').read()))
top = {f.split('/')[0] for f in files if '/' in f}
past = set(git('log', '--all', '--pretty=', '--name-only'))
gone = {os.path.basename(f) for f in past} - bases
def exists(p, doc):
    for c in (p, os.path.join(os.path.dirname(doc), p)):
        c = os.path.normpath(c)
        if c in files or c in dirs:
            return True
    return any(f.endswith('/' + p) for f in files) or any(d.endswith('/' + p) for d in dirs)
for doc in sorted(files):
    if not doc.endswith('.md') or doc.startswith(('k1-results/', 'research/', 'site/vendor/', 'kernel/k1/runs/')) or doc == 'CHANGELOG.md':
        continue
    for n, line in enumerate(open(doc, errors='ignore'), 1):
        bad = []
        for t in re.findall(r'\]\(([^)\s]+)\)', line):
            t = t.split('#')[0]
            if t and '://' not in t and not t.startswith('mailto:') and not exists(t, doc):
                bad.append(('enlace', t))
        for span in re.findall(r'`([^`]+)`', line):
            for t in span.split():
                t = t.strip('.,;:')
                m = re.match(r'(claude/[\w.-]+)$', t)
                if m:
                    if m[1] not in heads:
                        bad.append(('rama', t))
                    continue
                if '/' in t and t.split('/')[0] in top and re.match(r'[\w./+-]+$', t):
                    if 'NN-' not in t and re.search(r'\.(c|h|m|mm|cpp|py|sh|md|metal|yaml|yml|json|patch|plist|cu|comp|frag|vert)$', t) and not exists(t, doc):
                        bad.append(('archivo', t))
                elif re.match(r'[\w+-]+\.(c|h|m|mm|cpp|py|sh|md|metal)$', t) and t not in bases:
                    bad.append(('archivo', t))
            f = re.fullmatch(r'((?:nvg|nvga|nvgd|nvgfb|NVG)\w*)(\(\))?', span)
            if f and f[1] not in words and not f[1].isupper() and f[1] + '.' not in span and not any(b.startswith(f[1]) for b in bases):
                bad.append(('simbolo', span))
        for k, t in bad:
            if k in ('archivo', 'enlace') and (os.path.basename(t) in gone or t in past - files):
                k = 'borrado'
            print(f'{doc}:{n}: {k}: {t}')
