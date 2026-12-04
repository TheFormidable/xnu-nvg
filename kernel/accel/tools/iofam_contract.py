#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""iofam_contract.py BOOT_KC SYSTEM_KC BUILD OUT.json [--compare FORK_ACCEL_DIR]

NVGA-D2: the interoperability table NVGAccelerator needs for one macOS build, made from that build's own kernel
collections (lote A1: /System/Library/KernelCollections on the Mac). For each IOAcceleratorFamily2 class NVGA
subclasses it records:
  - the instance size, read from the class's MetaClass constructor (the `mov ecx, imm32` right before the call to
    OSMetaClass::OSMetaClass(name, super, size)); a class whose constructor does not show exactly one such value is
    reported, never guessed;
  - every vtable slot with its mangled name, whether it is pure (___cxa_pure_virtual) and whether the family exports
    it (a non-exported slot cannot be named by a third-party kext and must be forwarded through the base vtable).
With --compare, the sizes are checked against the fork's reconstructed headers (an oracle, not a source).
"""
import hashlib, importlib.util, json, os, re, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('kc_vtables', os.path.join(HERE, 'kc_vtables.py'))
kcv = importlib.util.module_from_spec(spec); spec.loader.exec_module(kcv)

FAMILY = 'com.apple.iokit.IOAcceleratorFamily2'
BASES = ['IOGraphicsAccelerator2', 'IOAccelResource2', 'IOAccelVidMemory', 'IOAccelSysMemory', 'IOAccelMemoryMap',
         'IOAccelTask', 'IOAccelEventMachineFast2', 'IOAccelLegacyDisplayMachine', 'IOAccelLegacyDisplayPipe',
         'IOAccelLegacySurface', 'IOAccelGLContext2', 'IOAccel2DContext2', 'IOAccelCLContext2', 'IOAccelVideoContext2']


def symbol_flags(kc, bundle):
    d = kc.d
    for name, vm, fo in kc.entries:
        if name != bundle:
            continue
        ncmds = struct.unpack_from('<I', d, fo + 16)[0]
        p = fo + 32
        for _ in range(ncmds):
            cmd, cs = struct.unpack_from('<II', d, p)
            if cmd == kcv.LC_SYMTAB:
                symoff, nsyms, stroff, _ = struct.unpack_from('<IIII', d, p + 8)
                out = {}
                for i in range(nsyms):
                    strx, typ, sect, desc, val = struct.unpack_from('<IBBHQ', d, symoff + 16 * i)
                    if typ & 0xe0 or not sect:
                        continue
                    e = d.index(b'\0', stroff + strx)
                    out[d[stroff + strx:e].decode(errors='replace')] = bool(typ & 1)
                return out
            p += cs
    return {}


def class_sizes(kc, bundle):
    sizes, unclear = {}, {}
    for n, v in kc.entry_symbols(bundle):
        m = re.match(r'__ZN(\d+)(\w+?)9MetaClassC2Ev$', n)
        if not m:
            continue
        cls = m.group(2)[:int(m.group(1))]
        code = kc.d[kc.fo(v):kc.fo(v) + 96]
        cands = set()
        for i in range(len(code) - 10):
            if code[i] == 0xb9 and code[i + 5] == 0xe8:   # mov ecx, imm32 ; call rel32
                cands.add(int.from_bytes(code[i + 1:i + 5], 'little'))
        if len(cands) == 1:
            sizes[cls] = cands.pop()
        else:
            unclear[cls] = sorted(hex(c) for c in cands)
    return sizes, unclear


def fork_sizes(path):
    out = {}
    for sub in ('iofam', 're'):
        for f in os.listdir(os.path.join(path, sub)):
            for l in open(os.path.join(path, sub, f), errors='replace'):
                if 'NM_ERA' in l:
                    continue
                m = re.search(r'k(\w+)Size = (0x[0-9a-fA-F]+)', l)
                if m:
                    out.setdefault(m.group(1), set()).add(int(m.group(2), 16))
    return out


def main():
    if len(sys.argv) < 5:
        raise SystemExit(__doc__)
    boot, system, build, out = sys.argv[1:5]
    bkc, skc = kcv.KC(boot), kcv.KC(system)
    vt = kcv.vtables(skc, FAMILY, None, {0: bkc}, 1)
    ext = symbol_flags(skc, FAMILY)
    sizes, unclear = class_sizes(skc, FAMILY)
    classes = {}
    for b in BASES:
        slots = vt.get('%d%s' % (len(b), b))
        if slots is None:
            raise SystemExit('no vtable for %s' % b)
        classes[b] = {
            'size': hex(sizes[b]) if b in sizes else None,
            'slots': [{'i': s['slot'], 'name': s['name'], 'pure': s['name'] == '___cxa_pure_virtual',
                       'exported': ext.get(s['name'], True)} for s in slots],
        }
    private = sorted({s['name'] for c in classes.values() for s in c['slots'] if not s['exported']})
    doc = {'build': build, 'family': FAMILY, 'boot_kc_sha256': hashlib.sha256(bkc.d).hexdigest(),
           'system_kc_sha256': hashlib.sha256(skc.d).hexdigest(), 'classes': classes,
           'private_slot_methods': private, 'sizes_all': {k: hex(v) for k, v in sorted(sizes.items())},
           'sizes_unclear': unclear}
    if '--compare' in sys.argv:
        fk = fork_sizes(sys.argv[sys.argv.index('--compare') + 1])
        doc['compare_fork_sizes'] = {k: {'fork': sorted(hex(x) for x in v), 'kc': hex(sizes[k]) if k in sizes else None,
                                         'match': k in sizes and sizes[k] in v} for k, v in sorted(fk.items())}
    json.dump(doc, open(out, 'w'), indent=None, separators=(',', ':'))
    print('%s: %d classes, %d private slot methods, %d sizes (%d unclear)' %
          (build, len(classes), len(private), len(sizes), len(unclear)))
    for b in BASES:
        c = classes[b]
        print('  %-28s size %-7s slots %3d pure %2d private %2d' % (b, c['size'], len(c['slots']),
              sum(s['pure'] for s in c['slots']), sum(not s['exported'] for s in c['slots'])))
    if 'compare_fork_sizes' in doc:
        bad = [k for k, v in doc['compare_fork_sizes'].items() if not v['match']]
        print('fork oracle: %d sizes compared, %d differ %s' % (len(doc['compare_fork_sizes']), len(bad), bad))


if __name__ == '__main__':
    main()
