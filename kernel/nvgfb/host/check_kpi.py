#!/usr/bin/env python3
"""List the undefined symbols of a kext that no public KPI it may link exports (the auxiliary kernel collection
refuses those: F1/K1 2026-12-04, _thread_call_cancel_wait). Symbols of IOGraphicsFamily (IOFramebuffer, IODisplay,
IOGraphics*) are left to the Mac's kmutil.
usage: check_kpi.py <xnu/config> <undefined.txt>   (xnu: github.com/apple-oss-distributions/xnu, config/)
"""
import fnmatch, os, sys

cfg, und = sys.argv[1], sys.argv[2]
exact, pats, private = set(), [], set()
for kpi in ('BSDKernel', 'IOKit', 'Libkern', 'Mach', 'Unsupported'):
    for f in (f'{kpi}.exports', f'{kpi}.x86_64.exports', f'{kpi}.x86_64.MacOSX.exports'):
        p = os.path.join(cfg, f)
        if os.path.exists(p):
            for line in open(p):
                t = line.split('#')[0].strip().split(':')[0].strip()
                if t:
                    (pats.append(t) if '*' in t else exact.add(t))
for f in ('Private.exports', 'Private.x86_64.exports', 'Private.x86_64.MacOSX.exports'):
    p = os.path.join(cfg, f)
    if os.path.exists(p):
        private.update(l.split('#')[0].strip().split(':')[0].strip() for l in open(p))
bad = []
for s in (l.strip() for l in open(und)):
    if not s or s in exact or any(fnmatch.fnmatchcase(s, p) for p in pats):
        continue
    if any(k in s for k in ('IOFramebuffer', 'IODisplay', 'IOGraphics')):
        continue
    bad.append(s + (' (Private KPI)' if s in private else ''))
print('\n'.join(bad) if bad else 'all undefined symbols are public KPI or IOGraphicsFamily')
sys.exit(1 if bad else 0)
