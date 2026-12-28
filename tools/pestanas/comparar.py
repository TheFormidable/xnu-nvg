#!/usr/bin/python3 -I
# SPDX-License-Identifier: GPL-3.0-only
# Resume una carpeta de pestanas.sh (mediana de repeticiones por modo y fase) y, con dos carpetas, compara A frente a B.
# uso: comparar.py DIR [DIR_B]
import sys, json, glob, os, statistics as st

def carga(d):
    o = {}
    for f in sorted(glob.glob(os.path.join(d, "*-[0-9]*.json"))):
        modo = os.path.basename(f).rsplit("-", 1)[0]
        for fa in json.load(open(f)).get("fases", []):
            o.setdefault((modo, fa["fase"]), []).append(fa)
    return o

def med(l, *k):
    v = []
    for x in l:
        for kk in k: x = (x or {}).get(kk) if isinstance(x, dict) else None
        if x is not None: v.append(x)
    return round(st.median(v), 1) if v else None

def fila(l):
    return {"FCP p50": med(l, "fcp", "p50"), "FCP p90": med(l, "fcp", "p90"), "inicio p50": med(l, "inicio_ms", "p50"),
            "load p50": med(l, "load", "p50"), "wall s": med(l, "wall_s"), "CPU GPU s": med(l, "cpu_s", "GPU"),
            "CPU renderer s": med(l, "cpu_s", "renderer"), "CPU browser s": med(l, "cpu_s", "browser"),
            "rAF >50ms": med(l, "fluidez", "over50"), "rAF max ms": med(l, "fluidez", "max_ms")}

A = carga(sys.argv[1]); B = carga(sys.argv[2]) if len(sys.argv) > 2 else None
for k in sorted(A):
    a = fila(A[k]); print(f"[{k[0]} {k[1]}] n={len(A[k])}")
    b = fila(B[k]) if B and k in B else None
    for n, x in a.items():
        if b: print(f"  {n:16} {x!s:>8}  vs {b[n]!s:>8}" + (f"  ({(x / b[n] - 1) * 100:+.0f} %)" if x and b[n] else ""))
        else: print(f"  {n:16} {x!s:>8}")
if not B and ("gpu", "RAFAGA") in A and ("sw", "RAFAGA") in A:
    g, s = fila(A[("gpu", "RAFAGA")]), fila(A[("sw", "RAFAGA")])
    if g["FCP p50"] and s["FCP p50"]:
        print(f"\nRáfaga FCP p50: GPU {g['FCP p50']} ms frente a sin GPU {s['FCP p50']} ms "
              f"({(g['FCP p50'] / s['FCP p50'] - 1) * 100:+.0f} %). Mucho peor con GPU = la causa está en nuestra pila; "
              "mirar *.sample-gpu.txt (pilas del proceso GPU) y *.log.txt.")
