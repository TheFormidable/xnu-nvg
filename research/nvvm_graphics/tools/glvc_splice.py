#!/usr/bin/env python3
"""Offline twin of the interposer's splice (interpose/air2nvvm_hook.c splice_glvc): air2nvvm's GLVC with the
device/driver parts of a GLVC the driver itself serialized (a capture's NNN-*.icd.glvc).

usage: glvc_splice.py <ours.glvc> <driver.glvc> <out.glvc> [--what dp,cgopts,opt,local]

dp and cgopts are copied whole, then glvSOLIDVersion is set back to ours (the driver's says GLVSOLID_Partial for
its SPIR-V lowering; air2nvvm writes SOLID complete); opt copies glvOptLevel/glvDebugInfoLevel; local copies
localSizeX/Y/Z. Everything else (epi flags, binding lists, records, bitcode) stays air2nvvm's.
"""
import re
import sys
import os

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import glvc  # noqa: E402


def section(y, key):
    m = re.search(r'^%s:.*\n(?:(?: .*|)\n)*' % re.escape(key), y, re.M)
    return m


def field(y, key):
    return re.search(r'^(\s*%s:)(.*)$' % re.escape(key), y, re.M)


def splice(ours, drv, what=('dp', 'cgopts', 'opt', 'local')):
    o, d = glvc.split(ours), glvc.split(drv)
    y = o['yaml'].decode().rstrip('\0')
    t = d['yaml'].decode().rstrip('\0')
    solid = field(y, 'glvSOLIDVersion')
    for sec in ('dp', 'cgopts'):
        if sec in what:
            a, b = section(y, sec), section(t, sec)
            if a and b:
                y = y[:a.start()] + b.group(0) + y[a.end():]
    if 'dp' in what and solid:
        m = field(y, 'glvSOLIDVersion')
        y = y[:m.start(2)] + solid.group(2) + y[m.end(2):]
    keys = (['glvOptLevel', 'glvDebugInfoLevel'] if 'opt' in what else []) + \
           (['localSizeX', 'localSizeY', 'localSizeZ'] if 'local' in what else [])
    for k in keys:
        a, b = field(y, k), field(t, k)
        if a and b:
            y = y[:a.start(2)] + b.group(2) + y[a.end(2):]
    return o['hdr'] + y.encode() + o['tables'] + o['bc']


if __name__ == '__main__':
    a = sys.argv[1:]
    if len(a) < 3:
        raise SystemExit(__doc__)
    what = a[a.index('--what') + 1].split(',') if '--what' in a else ('dp', 'cgopts', 'opt', 'local')
    open(a[2], 'wb').write(splice(open(a[0], 'rb').read(), open(a[1], 'rb').read(), what))
