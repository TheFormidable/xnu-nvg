#!/usr/bin/env python3
"""Selectores de los protocolos Metal del SDK de macOS que ninguna clase NVGMetal responde (auditoría 17-dic, causa 1).

uso: cruce_sdk.py HEADERS_DE_Metal.framework [DIR_FRONTAL]

HEADERS: .../MacOSX15.x.sdk/System/Library/Frameworks/Metal.framework/Headers. Lee cada @protocol (padres incluidos,
@optional marcado, API_UNAVAILABLE(macos) fuera) y lo cruza clase a clase con nvgmetal_selectores.py. Lo que la clase
hereda de MTLIOAccelDevice (Apple) no se ve aquí: NVGMTLDevice puede salir con falsos positivos de esa base.
Las clases NSProxy (NVGMTLRenderSubEncoder) reenvían todo: se omiten.
"""
import json, os, re, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
H = sys.argv[1]
FRONTAL = sys.argv[2] if len(sys.argv) > 2 else os.path.join(HERE, '..', '..', 'frontal')

def strip(s):
    s = re.sub(r'/\*.*?\*/', ' ', s, flags=re.S)
    return re.sub(r'//[^\n]*', '', s)

def sel(sig):
    sig = re.sub(r'^[-+]\s*\((?:[^()]|\([^()]*\))*\)\s*', '', sig.strip())
    parts = re.findall(r'(\w*)\s*:\s*\((?:[^()]|\([^()]*(?:\([^()]*\))*[^()]*\))*\)\s*\w+', sig)
    if parts:
        return ''.join(p + ':' for p in parts)
    m = re.match(r'(\w+)', sig)
    return m.group(1) if m else None

def sdk_protocols(h):
    protos = {}
    for f in sorted(os.listdir(h)):
        if not f.endswith('.h'):
            continue
        t = strip(open(os.path.join(h, f), errors='ignore').read())
        for m in re.finditer(r'@protocol\s+(\w+)\s*(?:<([^>]*)>)?\s*\n(.*?)@end', t, flags=re.S):
            P = protos.setdefault(m.group(1), {'parents': [p.strip() for p in (m.group(2) or '').split(',') if p.strip()], 'sels': {}})
            opt = False
            for st in m.group(3).split(';'):
                s = st.strip()
                if '@optional' in s: opt = True
                if '@required' in s: opt = False
                s = re.sub(r'@(optional|required)', '', s).strip()
                unavail = bool(re.search(r'API_UNAVAILABLE\([^)]*macos', s))
                s = re.sub(r'\b(API_AVAILABLE|API_UNAVAILABLE|API_DEPRECATED|API_DEPRECATED_WITH_REPLACEMENT|MTL_\w+|NS_\w+|__\w+)\s*(\((?:[^()]|\([^()]*\))*\))?', '', s)
                s = re.sub(r'\s+', ' ', s).strip()
                out = []
                if s.startswith('@property'):
                    a = re.match(r'@property\s*\(([^)]*)\)', s); attrs = a.group(1) if a else ''
                    n = re.search(r'(\w+)\s*$', s)
                    if not n: continue
                    n = n.group(1); g = re.search(r'getter\s*=\s*(\w+)', attrs)
                    out = [g.group(1) if g else n]
                    if 'readonly' not in attrs:
                        ss = re.search(r'setter\s*=\s*([\w:]+)', attrs)
                        out.append(ss.group(1) if ss else 'set' + n[0].upper() + n[1:] + ':')
                elif s[:1] in '-+':
                    x = sel(s)
                    out = [x] if x else []
                for o in out:
                    P['sels'][o] = {'opt': opt, 'unavail': unavail}
    return protos

sdk = sdk_protocols(H)
ours = json.loads(subprocess.check_output([sys.executable, os.path.join(HERE, '..', 'juegos', 'nvgmetal_selectores.py'), FRONTAL]))
C = ours['classes']

def lineage(n):
    out = []
    while n and n in C:
        out.append(n); n = C[n]['super']
    return out

def psels(p, seen=None):
    seen = seen or set(); r = {}
    if p in seen or p not in sdk: return r
    seen.add(p)
    for q in sdk[p]['parents']: r.update(psels(q, seen))
    r.update(sdk[p]['sels']); return r

total = 0
for n in sorted(C):
    lin = lineage(n)
    if not lin or C[lin[-1]]['super'] == 'NSProxy':
        continue
    protos = set().union(*(set(C[a]['protocols']) for a in lin))
    have = set().union(*(set(C[a]['selectors']) for a in lin))
    want = {}
    for p in protos:
        for s, a in psels(p).items(): want.setdefault(s, (p, a))
    miss = sorted((s, p, a) for s, (p, a) in want.items() if s not in have and not a['unavail'])
    if not miss: continue
    total += len(miss)
    print(f'## {n} ({", ".join(sorted(protos & set(sdk)))}): {len(miss)}')
    for s, p, a in miss: print(f'   {"(opt) " if a["opt"] else ""}{p}: {s}')
adopted = set().union(*(set(c['protocols']) for c in C.values()))
print('TOTAL', total)
print('protocolos sin clase NVGMetal:', ' '.join(p for p in sorted(sdk) if p not in adopted and sdk[p]['sels']))
