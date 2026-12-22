#!/usr/bin/env python3
"""Single table of the NVG_* environment switches the code reads (PC10).

  tools/interruptores.py           rewrites docs/INTERRUPTORES.md
  tools/interruptores.py --check   fails if the table is out of date
"""
import collections, pathlib, re, subprocess, sys

root = pathlib.Path(__file__).resolve().parent.parent
out = root / "docs/INTERRUPTORES.md"
files = subprocess.check_output(["git", "-C", str(root), "ls-files", "-z", "*.c", "*.h", "*.m", "*.mm", "*.cpp", "*.inc"],
                                text=True).split("\0")
use = collections.defaultdict(set)
for f in files:
    if not f or f.startswith(("k1-results/", "research/")) or pathlib.PurePath(f).name.startswith("test_") or "/tests/" in f:
        continue
    for name in re.findall(r'getenv\(\s*"(NVG[A-Z]*_[A-Z0-9_]+)"', (root / f).read_text(errors="replace")):
        use[name].add(f)
text = ("# Interruptores de entorno (NVG_*)\n\nGenerado por `tools/interruptores.py`; no editar a mano. %d interruptores que lee "
        "el código (sin pruebas).\n\n| Interruptor | Se lee en |\n|---|---|\n" % len(use))
text += "".join("| `%s` | %s |\n" % (n, ", ".join("`%s`" % f for f in sorted(use[n]))) for n in sorted(use))
if "--check" in sys.argv[1:]:
    if not out.exists() or out.read_text() != text:
        sys.exit("docs/INTERRUPTORES.md is out of date: run tools/interruptores.py")
    print("interruptores: %d, table up to date" % len(use))
else:
    out.write_text(text)
    print("interruptores: %d written" % len(use))
