#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""kdk_kpi.py KDK_ROOT OBJ.o|UNDEF.txt ...

NVGA-A7: would NVGAccelerator link on the build this KDK is for? Every symbol the given objects leave undefined must
be exported to third-party kexts by that build, through what Info.plist names in OSBundleLibraries:
  - the KPI symbol sets of System.kext/PlugIns (BSDKernel, IOKit, Libkern, Mach, Unsupported = com.apple.kpi.*;
    Private is reported apart, it is refused to a third-party kext);
  - the external (N_EXT) symbols of the families in FAMILIES.
A .txt is `nm -u` output of a linked kext, one symbol per line (take out first what our other kexts export).
Unlike check_kpi.py, which reads xnu's config/*.exports for one xnu version, the lists come from the build's own
binaries. Prints the symbols each source gives and the ones nobody gives; exit 1 if any.
"""
import importlib.util, os, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('kdk_macho', os.path.join(HERE, 'kdk_macho.py'))
km = importlib.util.module_from_spec(spec); spec.loader.exec_module(km)

EXT = 'System/Library/Extensions'
KPI = ['BSDKernel', 'IOKit', 'Libkern', 'Mach', 'Unsupported']
FAMILIES = ['IOAcceleratorFamily2', 'IOGraphicsFamily', 'IOPCIFamily', 'IOSurface', 'IOAudioFamily',
            'AppleGraphicsControl.kext/Contents/PlugIns/AppleGraphicsDeviceControl']


def symbol_set(path):
    """Every name of a KPI symbol set (they are undefined or indirect entries of an otherwise empty kext)."""
    m = km.MachO(path)
    return set(m.sym_by_index.values())


def kext_path(root, name, plugin=False):
    base = os.path.join(root, EXT, 'System.kext/PlugIns' if plugin else '', name + '.kext')
    name = os.path.basename(name)
    for p in (os.path.join(base, 'Contents/MacOS', name), os.path.join(base, name)):
        if os.path.isfile(p):
            return p
    return None


def undefined(obj):
    if obj.endswith('.txt'):
        return {w[-1] for w in (l.split() for l in open(obj)) if w and w[-1].startswith('_')}
    d = open(obj, 'rb').read()
    magic, cpu, _, ftype, ncmds = struct.unpack_from('<IiiII', d, 0)
    if magic != 0xfeedfacf:
        raise SystemExit('%s: not a 64-bit Mach-O object' % obj)
    p, out = 32, set()
    for _ in range(ncmds):
        cmd, cs = struct.unpack_from('<II', d, p)
        if cmd == 0x2:
            symoff, nsyms, stroff, _ = struct.unpack_from('<IIII', d, p + 8)
            for i in range(nsyms):
                strx, typ, sect, desc, val = struct.unpack_from('<IBBHQ', d, symoff + 16 * i)
                if not typ & 0xe0 and typ & 0x0e == 0 and typ & 1:
                    e = d.index(b'\0', stroff + strx)
                    out.add(d[stroff + strx:e].decode())
        p += cs
    return out


def main():
    args = sys.argv[1:]
    if len(args) < 2:
        raise SystemExit(__doc__)
    root, objs = args[0], args[1:]
    defined_here = set()
    undef = set()
    for o in objs:
        undef |= undefined(o)
    for o in (o for o in objs if not o.endswith('.txt')):   # a symbol one object defines and another uses is internal to the kext
        d = open(o, 'rb').read()
        magic, cpu, _, ftype, ncmds = struct.unpack_from('<IiiII', d, 0)
        p = 32
        for _ in range(ncmds):
            cmd, cs = struct.unpack_from('<II', d, p)
            if cmd == 0x2:
                symoff, nsyms, stroff, _ = struct.unpack_from('<IIII', d, p + 8)
                for i in range(nsyms):
                    strx, typ, sect, desc, val = struct.unpack_from('<IBBHQ', d, symoff + 16 * i)
                    if not typ & 0xe0 and typ & 0x0e == 0x0e and typ & 1:
                        e = d.index(b'\0', stroff + strx)
                        defined_here.add(d[stroff + strx:e].decode())
            p += cs
    undef -= defined_here
    sources = {}
    for k in KPI + ['Private']:
        path = kext_path(root, k, plugin=True)
        sources['kpi.' + k] = symbol_set(path) if path else set()
    for f in FAMILIES:
        path = kext_path(root, f)
        sources[f] = {n for n, v, t in km.MachO(path).symbols if t & 1} if path else set()
    given, missing, private = {}, [], []
    for s in sorted(undef):
        src = next((k for k in sources if k != 'kpi.Private' and s in sources[k]), None)
        if src:
            given.setdefault(src, []).append(s)
        elif s in sources['kpi.Private']:
            private.append(s)
        else:
            missing.append(s)
    print('%s: %d undefined symbols in %d objects' % (root, len(undef), len(objs)))
    for k, v in given.items():
        print('  %-28s %4d' % (os.path.basename(k), len(v)))
    for s in private:
        print('  PRIVATE only (kmutil refuses it): %s' % s)
    for s in missing:
        print('  MISSING: %s' % s)
    print('%s: %d missing, %d private-only' % ('FAIL' if missing or private else 'PASS', len(missing), len(private)))
    sys.exit(1 if missing or private else 0)


if __name__ == '__main__':
    main()
