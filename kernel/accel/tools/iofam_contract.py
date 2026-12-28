#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""iofam_contract.py BOOT_KC SYSTEM_KC BUILD OUT.json [--compare FORK_ACCEL_DIR]

NVGA-D2: the interoperability table NVGAccelerator needs for one macOS build, made from that build's own kernel
collections (lote A1: /System/Library/KernelCollections on the Mac). For each IOAcceleratorFamily2 class NVGA
subclasses it records:
  - the instance size, read from the class's MetaClass constructor (the `mov ecx, imm32` right before the call to
    OSMetaClass::OSMetaClass(name, super, size)); a class whose constructor does not show exactly one such value is
    reported, never guessed;
  - every vtable slot with its mangled name, whether it is pure (___cxa_pure_virtual) and whether the family exports
    it (a non-exported slot cannot be named by a third-party kext and must be forwarded through the base vtable);
  - its superclass, read from the same constructor (the `lea|mov rdx, [rip+X]` that loads super's gMetaClass);
  - for a pure slot, the method it stands for: the name the same slot has in a subclass that implements it, in the
    family itself or in an Apple GPU driver of the same collection (AMDRadeonX*, AppleIntel*Graphics,
    AppleParavirtGPU), with the class stripped.
With --compare, the sizes are checked against the reference driver's reconstructed headers (an oracle, not a source).
"""
import hashlib, importlib.util, json, os, re, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('kc_vtables', os.path.join(HERE, 'kc_vtables.py'))
kcv = importlib.util.module_from_spec(spec); spec.loader.exec_module(kcv)

FAMILY = 'com.apple.iokit.IOAcceleratorFamily2'
BASES = ['IOGraphicsAccelerator2', 'IOAccelResource2', 'IOAccelVidMemory', 'IOAccelSysMemory', 'IOAccelMemoryMap',
         'IOAccelTask', 'IOAccelEventMachineFast2', 'IOAccelLegacyDisplayMachine', 'IOAccelLegacyDisplayPipe',
         'IOAccelLegacySurface', 'IOAccelGLContext2', 'IOAccel2DContext2', 'IOAccelCLContext2', 'IOAccelVideoContext2',
         # A4: the user clients the family makes through a factory NVGA overrides (newDevice, newSharedUserClient,
         # newCommandQueue), subclassed only to count their selectors (nvga-selectors)
         'IOAccelDevice2', 'IOAccelSharedUserClient2', 'IOAccelCommandQueue']
# Family classes between a base and its root (their own vtables say which slots each one introduces or overrides).
INTERMEDIATE = ['IOAccelMemory', 'IOAccelEventMachine2', 'IOAccelDisplayMachine', 'IOAccelDisplayPipe', 'IOAccelSurface',
                'IOAccelContext2', 'IOAccelSubmitter2']
# Classes outside the family the chains end in: their vtables come from the kernel (boot KC) and IOGraphicsFamily.
ROOTS = [('com.apple.kernel', 'OSMetaClassBase'), ('com.apple.kernel', 'OSObject'),
         ('com.apple.kernel', 'IORegistryEntry'), ('com.apple.kernel', 'IOService'),
         ('com.apple.kernel', 'IOUserClient'), ('com.apple.iokit.IOGraphicsFamily', 'IOAccelerator')]
ROOT_SUPER = {'OSObject': 'OSMetaClassBase', 'IORegistryEntry': 'OSObject', 'IOService': 'IORegistryEntry',
              'IOUserClient': 'IOService', 'IOAccelerator': 'IOService'}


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


def class_supers(kc, bundle, names, others):
    """class -> superclass name, from the rdx argument of OSMetaClass::OSMetaClass in the MetaClass constructor."""
    out = {}
    for n, v in kc.entry_symbols(bundle):
        m = re.match(r'__ZN(\d+)(\w+?)9MetaClassC2Ev$', n)
        if not m:
            continue
        cls = m.group(2)[:int(m.group(1))]
        code = kc.d[kc.fo(v):kc.fo(v) + 96]
        for i in range(len(code) - 7):
            if code[i] == 0x48 and code[i + 1] in (0x8d, 0x8b) and code[i + 2] == 0x15:
                tgt = v + i + 7 + struct.unpack_from('<i', code, i + 3)[0]
                sym = None
                if code[i + 1] == 0x8d:
                    sym = names.get(tgt)
                else:   # through a GOT word: a chained pointer into this collection or the boot one
                    s = kc.slot(tgt)
                    if s and s['target_off'] is not None:
                        k, nm = (kc, names) if s['level'] == 1 else others[s['level']]
                        sym = nm.get(k.base + s['target_off'])
                mm = re.match(r'__ZN(\d+)(\w+)10gMetaClassE$', sym or '')
                if mm and len(mm.group(2)) == int(mm.group(1)):
                    out[cls] = mm.group(2)
                break
    return out


def method_of(mangled, cls):
    """__ZN[K]<len><cls><method...>  ->  [K]<method...>: the method part, mangled, without the class; a leading K
    keeps a const method's qualifier (__ZNK)."""
    for k in ('', 'K'):
        pre = '__ZN%s%d%s' % (k, len(cls), cls)
        if mangled and mangled.startswith(pre):
            return k + mangled[len(pre):]
    return None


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
    snames, bnames = skc.all_symbols(), bkc.all_symbols()
    supers = {}
    drivers = [n for n, _, _ in skc.entries if re.search(r'AMDRadeonX\d+$|AppleIntel\w+Graphics$|AppleParavirtGPU$', n)]
    for bundle in [FAMILY] + drivers:
        supers.update(class_supers(skc, bundle, snames, {0: (bkc, bnames)}))
    impl_vt = {}
    for bundle in [FAMILY] + drivers:   # a family subclass (IOAccelContext2 for IOAccelSubmitter2) also names a pure
        for cls, sl in kcv.vtables(skc, bundle, None, {0: bkc}, 1).items():
            impl_vt[re.sub(r'^\d+', '', cls)] = (bundle, sl)

    supers_all = dict(supers)
    for r, sup in ROOT_SUPER.items():
        supers_all.setdefault(r, sup)

    def chain(c):
        out = []
        while c in supers_all and c not in out:
            out.append(c); c = supers_all[c]
        return out + [c]
    # Root vtables: the kernel's own copy leaves many slots unnamed (its symbol table is partial), so a slot is named
    # by the root's vtable when it can be and else by the same slot of a family class descending from that root.
    fam_vt = kcv.vtables(skc, FAMILY, None, {0: bkc}, 1)
    roots = {}
    for bundle, r in ROOTS:
        for k, lv, oth in ((bkc, 0, {}), (skc, 1, {0: bkc})):
            if not any(n == bundle for n, _, _ in k.entries):
                continue
            sl = kcv.vtables(k, bundle, [r], oth, lv).get('%d%s' % (len(r), r))
            if not sl:
                continue
            rs = class_sizes(k, bundle)[0].get(r)
            names = [x['name'] for x in sl]
            from_desc = {}
            for cls, fsl in fam_vt.items():
                cls = re.sub(r'^\d+', '', cls)
                if r in chain(cls)[1:] and len(fsl) >= len(sl):
                    for x in fsl[:len(sl)]:
                        if x['name'] and x['slot'] not in from_desc:
                            from_desc[x['slot']] = x['name']
            roots[r] = {'bundle': bundle, 'super': ROOT_SUPER.get(r), 'size': hex(rs) if rs else None,
                        'slots': [{'i': i, 'name': names[i], 'seen_as': None if names[i] else from_desc.get(i)}
                                  for i in range(len(sl))]}
            break

    classes = {}
    for b in BASES + INTERMEDIATE:
        slots = vt.get('%d%s' % (len(b), b))
        if slots is None:
            raise SystemExit('no vtable for %s' % b)
        rows = [{'i': s['slot'], 'name': s['name'], 'pure': s['name'] == '___cxa_pure_virtual',
                 'exported': ext.get(s['name'], True)} for s in slots]
        for r in rows:
            if not r['pure']:
                continue
            # the slot belongs to the highest family ancestor whose vtable already has it; every descendant of that
            # ancestor (an Apple driver's sibling of b included) implements the same method there
            owner = b
            for a in chain(b)[1:]:
                fam = vt.get('%d%s' % (len(a), a))
                if fam is None or r['i'] >= len(fam):
                    break
                owner = a
            r['owner'] = owner
            seen = {}
            for cls, (bundle, sl) in impl_vt.items():
                if owner not in chain(cls)[1:] or r['i'] >= len(sl):
                    continue
                for c in chain(cls):   # the slot's name in the nearest class that defines it
                    meth = method_of(sl[r['i']]['name'], c)
                    if meth:
                        seen.setdefault(meth, []).append(('%s (%s)' % (cls, bundle.split('.')[-1]), sl[r['i']]['name']))
                        break
            if len(seen) == 1:
                r['impl_method'] = next(iter(seen))
                hits = sorted(next(iter(seen.values())))
                r['impl_seen_in'] = [h[0] for h in hits][:4]
                r['impl_symbol'] = hits[0][1]   # one implementing symbol, to demangle the parameters exactly
            elif seen:
                r['impl_conflict'] = {k: sorted(h[0] for h in v)[:3] for k, v in seen.items()}
        need = ['__ZN%d%s10gMetaClassE' % (len(b), b), '__ZN%d%sC2EPK11OSMetaClass' % (len(b), b),
                '__ZN%d%sD2Ev' % (len(b), b), '__ZTV%d%s' % (len(b), b)]
        classes[b] = {'size': hex(sizes[b]) if b in sizes else None, 'super_chain': chain(b)[1:], 'slots': rows,
                      'kind': 'base' if b in BASES else 'intermediate',
                      'link_symbols': {n: ('exported' if ext.get(n) else 'missing' if n not in ext else 'private')
                                       for n in need}}
    private = sorted({s['name'] for c in classes.values() for s in c['slots'] if not s['exported']})
    doc = {'build': build, 'family': FAMILY, 'boot_kc_sha256': hashlib.sha256(bkc.d).hexdigest(),
           'system_kc_sha256': hashlib.sha256(skc.d).hexdigest(), 'classes': classes,
           'private_slot_methods': private, 'sizes_all': {k: hex(v) for k, v in sorted(sizes.items())},
           'sizes_unclear': unclear, 'supers': dict(sorted(supers.items())), 'roots': roots}
    if '--compare' in sys.argv:
        fk = fork_sizes(sys.argv[sys.argv.index('--compare') + 1])
        doc['compare_ref_sizes'] = {k: {'ref': sorted(hex(x) for x in v), 'kc': hex(sizes[k]) if k in sizes else None,
                                         'match': k in sizes and sizes[k] in v} for k, v in sorted(fk.items())}
    json.dump(doc, open(out, 'w'), indent=None, separators=(',', ':'))
    print('%s: %d classes, %d private slot methods, %d sizes (%d unclear)' %
          (build, len(classes), len(private), len(sizes), len(unclear)))
    for b in BASES + INTERMEDIATE:
        c = classes[b]
        pure = [s for s in c['slots'] if s['pure']]
        print('  %-28s size %-7s slots %3d pure %2d (named %2d) private %2d  <- %s' % (
              b, c['size'], len(c['slots']), len(pure), sum('impl_method' in s for s in pure),
              sum(not s['exported'] for s in c['slots']), ' <- '.join(c['super_chain'])))
    print('roots: ' + ', '.join('%s %d %s' % (r, len(v['slots']), v['size']) for r, v in roots.items()))
    unnamed = {r: [x['i'] for x in v['slots'] if not (x['name'] or x['seen_as'])] for r, v in roots.items()}
    print('root slots without a name: %s' % ({r: u for r, u in unnamed.items() if u} or 'none'))
    bad = ['%s %s' % (n, st) for c in classes.values() for n, st in c['link_symbols'].items() if st != 'exported']
    print('link symbols not exported: %s' % (bad or 'none'))
    if 'compare_ref_sizes' in doc:
        bad = [k for k, v in doc['compare_ref_sizes'].items() if not v['match']]
        print('reference oracle: %d sizes compared, %d differ %s' % (len(doc['compare_ref_sizes']), len(bad), bad))


if __name__ == '__main__':
    main()
