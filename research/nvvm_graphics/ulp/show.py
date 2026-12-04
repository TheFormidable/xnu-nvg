#!/usr/bin/env python3
"""Print cpu_run's / gpu eval's JSON lines as a table. usage: show.py <x.jsonl>"""
import json, sys
for l in open(sys.argv[1]):
    j = json.loads(l)
    f = lambda v: v if isinstance(v, str) else f'{v:.4g}'  # noqa: E731
    print(f"{j['src']} {j['entry']:16} {j['subset']:22} {j['bound']:34} n={j['n']:8} fails={j['fails']} "
          f"maxulp={f(j['max_ulp']):<10} maxabs={f(j['max_abs']):<10} worst a={f(j['worst']['a'])} b={f(j['worst']['b'])}")
