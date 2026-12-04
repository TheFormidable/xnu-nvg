#!/usr/bin/env python3
"""Offline twin of the interposer's splice (interpose/air2nvvm_hook.c splice_glvc): air2nvvm's GLVC with the
device/driver parts of a GLVC the driver itself serialized (a capture's NNN-*.icd.glvc).

usage: glvc_splice.py <ours.glvc> <driver.glvc> <out.glvc> [--what dp,cgopts,opt,local,records]

dp and cgopts are copied whole, then glvSOLIDVersion is set back to ours (the driver's says GLVSOLID_Partial for
its SPIR-V lowering; air2nvvm writes SOLID complete); opt copies glvOptLevel/glvDebugInfoLevel; local copies
localSizeX/Y/Z. records copies, into each of our type records, the words in which the ICD's lowering wrote where the
pipeline layout put that resource (RESOLVED below: descriptor kind, constant-bank/heap location, ...), from the
driver's record of the same resource (class, set, binding, composite kind; push members by member index). Without
them NVIDIA's compiler cannot place a storage buffer or a push member (no LDG/STG, or everything behind it is
deleted at glvOptLevel 2); with them air2nvvm's integerOracle compiles at level 2 to the driver's 136 instructions.
A bound record with no counterpart in the driver's GLVC is an error: the pipeline layout does not have it.
Threadgroup arrays are not bound: the n-th of ours takes array word 31 and element word 26 from the n-th of the
driver's, which must have the same size and 32-bit scalar elements (air2nvvm's [N x u32]); without these two words
the access chain into it loses its index or is deleted (CONTRACT.md §11f).
Everything else (epi flags, binding lists, the other record words, bitcode) stays air2nvvm's.
"""
import struct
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


FF = 0xffffffff
RESOLVED = (3, 26, 27, 28, 29, 38, 39, 40, 41, 42, 43, 44)
CLS_PUSH, CLS_PUSH_MEMBER = 0x2010, 0x2200
CLS_SHARED, VAR = 0x20000, 0x100000
SHARED_ARRAY_RESOLVED, SHARED_ELEM_RESOLVED = (31,), (26,)


def _shared_arrays(rs):
    """indices of the threadgroup array records (the element record follows each)"""
    return [i for i, w in enumerate(rs) if w[2] & 0xffff == 0 and w[2] & CLS_SHARED and w[2] & VAR and w[1] == 2]


def _records(tables):
    return [list(struct.unpack_from('<66I', tables, 1 + 264 * i)) for i in range((len(tables) - 1) // 264)]


def _key(w):
    cls = w[2] & 0xffff
    if cls == CLS_PUSH_MEMBER:
        return ('push', w[10])
    if cls == CLS_PUSH:
        return ('push-block',)
    if w[12] == FF or w[21] == FF:
        return None
    return (cls & ~0x40, w[21], w[12], w[1])


def resolve_records(ours_tables, n_type, drv_tables, n_drv, shared='driver'):
    """ours_tables/drv_tables: the blob after the YAML (NUL, type records, binding records)."""
    ro, rd = _records(ours_tables)[:n_type], _records(drv_tables)[:n_drv]
    dmap = {}
    for w in rd:
        k = _key(w)
        if k is not None:
            dmap.setdefault(k, w)
    copied, missing = 0, []
    for w in ro:
        k = _key(w)
        if k is None:
            continue
        d = dmap.get(k)
        if d is None:
            missing.append(k)
            continue
        for i in RESOLVED + ((31,) if w[1] == 2 else ()):  # 31 of a bound array: its element stride (heap image[]: 4)
            if i == 26 and w[1] in (1, 2):
                continue  # member count / array length stay ours
            if w[i] != d[i]:
                w[i] = d[i]
                copied += 1
    if missing:
        raise ValueError(f'records with no counterpart in the driver GLVC (not in the pipeline layout): {missing}')
    so, sd = (_shared_arrays(ro), _shared_arrays(rd)) if shared == 'driver' else ([], [])  # 'ours': already set
    if len(so) != len(sd):
        raise ValueError(f'{len(so)} threadgroup arrays here, {len(sd)} in the driver GLVC')
    for i, j in zip(so, sd):
        a, e, da, de = ro[i], ro[i + 1], rd[j], rd[j + 1]
        if a[22] != da[22] or de[1] != 0 or de[22] != 4 or de[23] != 4:
            raise ValueError(f'threadgroup array #{so.index(i)}: {a[22]} bytes of 4-byte words here, the driver has '
                             f'{da[22]} bytes of {de[22]}-byte elements (composite {de[1]})')
        if not da[31] or not de[26]:
            raise ValueError(f'threadgroup array #{so.index(i)}: the driver GLVC has no resolved words for it '
                             '(not lowered by the ICD); the access chain would be deleted')
        for w, d, words in ((a, da, SHARED_ARRAY_RESOLVED), (e, de, SHARED_ELEM_RESOLVED)):
            for k in words:
                if w[k] != d[k]:
                    w[k] = d[k]
                    copied += 1
    out = b'\0' + b''.join(struct.pack('<66I', *w) for w in ro) + ours_tables[1 + 264 * len(ro):]
    return out, copied


def splice(ours, drv, what=('dp', 'cgopts', 'opt', 'local', 'records'), shared='driver'):
    o, d = glvc.split(ours), glvc.split(drv)
    y = o['yaml'].decode().rstrip('\0')
    t = d['yaml'].decode().rstrip('\0')
    solid = field(y, 'glvSOLIDVersion')
    crd = field(y, 'canReplaceConstantDepth')
    for sec in ('dp', 'cgopts'):
        if sec in what:
            a, b = section(y, sec), section(t, sec)
            if a and b:
                y = y[:a.start()] + b.group(0) + y[a.end():]
    if 'dp' in what and solid:
        m = field(y, 'glvSOLIDVersion')
        y = y[:m.start(2)] + solid.group(2) + y[m.end(2):]
    # canReplaceConstantDepth stays ours (false): with the driver's true the compiler drops a constant fragment
    # depth from the NVuc and the substituted pipeline lost it (MetalTest discard_depth_export, window n8)
    if 'dp' in what and crd:
        m = field(y, 'canReplaceConstantDepth')
        if m:
            y = y[:m.start(2)] + crd.group(2) + y[m.end(2):]
    keys = (['glvOptLevel', 'glvDebugInfoLevel'] if 'opt' in what else []) + \
           (['localSizeX', 'localSizeY', 'localSizeZ'] if 'local' in what else [])
    for k in keys:
        a, b = field(y, k), field(t, k)
        if a and b:
            y = y[:a.start(2)] + b.group(2) + y[a.end(2):]
    tables = o['tables']
    if 'records' in what:
        tables, _ = resolve_records(o['tables'], o['info']['entry_points'], d['tables'], d['info']['entry_points'], shared)
    return o['hdr'] + y.encode() + tables + o['bc']


def own_shared_words(blob):
    """Threadgroup arrays resolved without the driver (pb29): every ICD lowering of a [N x u32] threadgroup array in the
    captures (14 of 16 compiles; the 2 others leave both 0) writes 4 in array word 31 and 4 in element word 26. On the
    CPU (2026-12-04) word 31 is the element stride the compiler addresses by (4 on air2nvvm's [N x i16] / [N x i8]
    blocks gives STS.U16 [l.X4], out of the block; 2 / 1 gives STS.U16 [2l], STS.U8 [l]) and word 26 is not the size
    (2 / 1 there sends the array to global memory, STG.E.U16 at c[0][0]): 4 for every element type, like the driver's.
    So word 31 = the element stride, word 26 = 4. Then splice(..., shared='ours'). A GPU run (pb29) checks it."""
    g = glvc.split(blob)
    n = g['info']['entry_points']
    rs = _records(g['tables'])[:n]
    for i in _shared_arrays(rs):
        a, e = rs[i], rs[i + 1]
        a[31], e[26] = e[22], 4
    tables = b'\0' + b''.join(struct.pack('<66I', *w) for w in rs) + g['tables'][1 + 264 * n:]
    return g['hdr'] + g['yaml'] + tables + g['bc']


if __name__ == '__main__':
    a = sys.argv[1:]
    if len(a) < 3:
        raise SystemExit(__doc__)
    what = a[a.index('--what') + 1].split(',') if '--what' in a else ('dp', 'cgopts', 'opt', 'local', 'records')
    open(a[2], 'wb').write(splice(open(a[0], 'rb').read(), open(a[1], 'rb').read(), what))
