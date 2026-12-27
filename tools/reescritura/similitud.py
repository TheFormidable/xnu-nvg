#!/usr/bin/env python3
"""Cuánto del fichero nuevo coincide con el viejo, sin enseñar el viejo.

    similitud.py NUEVO REV:RUTA [REV:RUTA ...] [--max 10]

Solo imprime porcentajes y números de línea del NUEVO. "literal" compara los
tokens tal cual; "estructural" iguala nombres y números (detecta renombrados).
Comentarios y formato no cuentan. Sale con 1 si "literal" pasa de --max.
Es un aviso para revisar, no una prueba legal.
"""
import argparse
import collections
import re
import subprocess
import sys

N_LITERAL, N_ESTRUCTURAL = 12, 24
_TOKEN = re.compile(
    r'(?P<fuera>/\*.*?\*/|//[^\n]*|\s+)|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\''
    r"|[A-Za-z_]\w*|\d[\w.]*|<<=|>>=|->|\+\+|--|<<|>>|<=|>=|==|!=|&&|\|\||[-+*/%&|^]=|.",
    re.S,
)
_CLAVE = frozenset(
    "if else for while do switch case default break continue return goto sizeof "
    "struct union enum typedef static const void int char float double long short "
    "unsigned signed bool".split()
)
Resultado = collections.namedtuple("Resultado", "literal estructural lineas")


def _tokens(texto):
    linea = 1
    for m in _TOKEN.finditer(texto):
        if m.group("fuera") is None:
            yield m.group(), linea
        linea += m.group().count("\n")


def _forma(t):
    if t[0].isdigit():
        return "0"
    if (t[0].isalpha() or t[0] == "_") and t not in _CLAVE:
        return "x"
    return t


def _cubiertos(nuevo, viejos, n):
    """Índices de tokens de `nuevo` dentro de algún tramo de n igual en `viejos`."""
    vistos = {tuple(v[i : i + n]) for v in viejos for i in range(len(v) - n + 1)}
    dentro = set()
    for i in range(len(nuevo) - n + 1):
        if tuple(nuevo[i : i + n]) in vistos:
            dentro.update(range(i, i + n))
    return dentro


def comparar(nuevo, viejos):
    nt = list(_tokens(nuevo))
    crudos = [t for t, _ in nt]
    base = [[t for t, _ in _tokens(v)] for v in viejos]
    lit = _cubiertos(crudos, base, N_LITERAL)
    est = _cubiertos(
        [_forma(t) for t in crudos], [[_forma(t) for t in v] for v in base], N_ESTRUCTURAL
    )
    pct = lambda s: round(100.0 * len(s) / len(nt), 1) if nt else 0.0
    return Resultado(pct(lit), pct(est), sorted({nt[i][1] for i in lit}))


def _rangos(lineas):
    r = []
    for x in lineas:
        if r and x == r[-1][1] + 1:
            r[-1][1] = x
        else:
            r.append([x, x])
    return ", ".join(str(a) if a == b else f"{a}-{b}" for a, b in r)


def main():
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("nuevo")
    p.add_argument("viejos", nargs="+", metavar="REV:RUTA")
    p.add_argument("--max", type=float, default=10.0)
    a = p.parse_args()
    with open(a.nuevo, encoding="utf-8", errors="replace") as f:
        nuevo = f.read()
    viejos = [
        subprocess.run(["git", "show", v], check=True, capture_output=True).stdout.decode(
            "utf-8", "replace"
        )
        for v in a.viejos
    ]
    r = comparar(nuevo, viejos)
    print(f"literal {r.literal}%  estructural {r.estructural}%")
    if r.lineas:
        print("líneas del nuevo que coinciden:", _rangos(r.lineas))
    return 1 if r.literal > a.max else 0


if __name__ == "__main__":
    sys.exit(main())
