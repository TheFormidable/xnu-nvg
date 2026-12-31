#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 TheFormidable
# SPDX-License-Identifier: GPL-3.0-only
"""Compila y ejecuta las pruebas generadas (una función del driver por archivo). Solo macOS.

  python3 tests/generadas/correr.py [texto]   solo las que contengan «texto» en el nombre

Cada prueba corre sin red, sin IOKit (no llega a la GPU), sin servicios del sistema y sin escribir fuera de su carpeta temporal.
"""
import glob, os, re, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.realpath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
DIRS = ["kernel/accel", "kernel/nvgfb", "kernel/xnu", "kernel/audio", "kernel/gpusel", "kernel/display", "native", "metal", "gl"]
INC = sorted({os.path.dirname(p) for d in DIRS for p in glob.glob(f"{ROOT}/{d}/**/*.h", recursive=True)}
             | set(glob.glob(f"{ROOT}/**/include", recursive=True)))
INC = [f for p in [ROOT] + INC if "/research/" not in p for f in ("-I", p)]


def run_one(test):
    source = re.search(r'^#include "([^"]+)"', open(test).read(), re.M).group(1)
    cxx = source.endswith((".cpp", ".cc", ".hpp"))
    cmd = ["c++", "-std=c++17", "-x", "c++"] if cxx else ["cc", "-std=gnu11"]
    with tempfile.TemporaryDirectory(prefix="nvg-gen-") as d:
        d = os.path.realpath(d)
        p = subprocess.run(cmd + ["-w", "-UNDEBUG", "-I", os.path.dirname(f"{ROOT}/{source}")] + INC + [test, "-o", d + "/t"],
                           capture_output=True, text=True, errors="replace", timeout=120)
        if p.returncode: return "no compila: " + p.stderr[:300]
        profile = (f'(version 1)(allow default)(deny network*)(deny iokit-open*)(deny mach-lookup)(deny file-write*)'
                   f'(allow file-write* (subpath "{d}") (literal "/dev/null"))')
        try:
            p = subprocess.run(["/usr/bin/sandbox-exec", "-p", profile, d + "/t"], capture_output=True, text=True,
                               errors="replace", timeout=20, cwd=d, env={"PATH": "/usr/bin:/bin", "HOME": d, "TMPDIR": d})
        except subprocess.TimeoutExpired:
            return "se quedó colgada"
        if p.returncode: return f"código {p.returncode}: " + (p.stdout + p.stderr)[-300:]


def main():
    if sys.platform != "darwin": sys.exit("solo macOS: las pruebas se verificaron contra la compilación de macOS")
    tests = sorted(t for t in glob.glob(HERE + "/*.c") if (sys.argv[1] if len(sys.argv) > 1 else "") in os.path.basename(t))
    bad = 0
    for t in tests:
        err = run_one(t)
        if err:
            bad += 1
            print("FALLA", os.path.basename(t), err)
    print(f"{len(tests)} pruebas, {bad} fallan")
    sys.exit(1 if bad or not tests else 0)


main()
