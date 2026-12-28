#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""kdk_contract.py KDK_ROOT BUILD OUT.json [--dmg KDK.dmg] [--no-dwarf]

NVGA-A7 (2508c38b:docs/historico/diseno/NVGA-A7-cabeceras-kdk.md): the interoperability table of iofam_contract.py, made from one build's Kernel
Debug Kit instead of the Mac's kernel collections. KDK_ROOT is the unpacked KDK.pkg payload (the directory holding
System/Library). The output has the schema of interop/iofam2-25G342.json, so gen_family_headers.py and
check_vtable_obj.py take it unchanged; it adds, compatibly:
  - 'source': 'kdk', 'kdk_dmg' and 'kdk_dmg_sha256' (with --dmg), 'family_version' (CFBundleVersion), and the SHA-256
    of every binary read ('binaries');
  - for each root (kernel classes and IOGraphicsFamily's IOAccelerator), from the dSYM's DWARF when the KDK ships one:
    'dwarf_size', 'fields' (every data member: name, type, offset, access, bit offset and size of a bit-field;
    base classes as '<base>') and 'virtuals' (slot -> linkage name and return type of every virtual the class itself declares).

Sources, all from the KDK (Apple's binaries, not stripped):
  - IOAcceleratorFamily2.kext: vtables, sizes and superclasses (MetaClass constructors, as iofam_contract.py),
    exported flags (N_EXT);
  - the Apple GPU drivers the KDK carries (AMDRadeonX*, AppleIntel*Graphics, AppleParavirtGPU): names of pure slots;
  - System/Library/Kernels/kernel and IOGraphicsFamily.kext: the roots' vtables and sizes;
  - kernel.dSYM and IOGraphicsFamily.kext.dSYM (DWARF, read with llvm-dwarfdump): the roots' fields and virtuals.
The KDK ships no dSYM for IOAcceleratorFamily2: its classes get no field layout (only sizes).
"""
import glob, hashlib, importlib.util, json, os, plistlib, re, struct, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))


def _load(name):
    spec = importlib.util.spec_from_file_location(name, os.path.join(HERE, name + '.py'))
    mod = importlib.util.module_from_spec(spec); spec.loader.exec_module(mod)
    return mod


km = _load('kdk_macho')
ic = _load('iofam_contract')   # BASES, INTERMEDIATE, ROOTS, ROOT_SUPER, method_of: the same lists as the KC table

FAMILY = ic.FAMILY
EXT = 'System/Library/Extensions'
DRIVER_RE = r'AMDRadeonX\d+$|AppleIntel\w+Graphics$|AppleParavirtGPU$'


def sha256(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for chunk in iter(lambda: f.read(1 << 20), b''):
            h.update(chunk)
    return h.hexdigest()


def kext_binary(root, name):
    for rel in ('%s/%s.kext/Contents/MacOS/%s' % (EXT, name, name), '%s/%s.kext/%s' % (EXT, name, name)):
        if os.path.isfile(os.path.join(root, rel)):
            return rel
    return None


def kext_version(root, name):
    for rel in ('%s/%s.kext/Contents/Info.plist' % (EXT, name), '%s/%s.kext/Info.plist' % (EXT, name)):
        p = os.path.join(root, rel)
        if os.path.isfile(p):
            with open(p, 'rb') as f:
                return str(plistlib.load(f).get('CFBundleVersion'))
    return None


def metaclass_ctors(m):
    for n, v in m.entry_symbols():
        mm = re.match(r'__ZN(\d+)(\w+?)9MetaClassC2Ev$', n)
        if mm:
            yield mm.group(2)[:int(mm.group(1))], v


def class_sizes(m):
    """class -> instance size: the `mov ecx, imm32 ; call` that passes it to OSMetaClass::OSMetaClass."""
    sizes, unclear = {}, {}
    for cls, v in metaclass_ctors(m):
        code = m.d[m.fo(v):m.fo(v) + 96]
        cands = set()
        for i in range(len(code) - 10):
            if code[i] == 0xb9 and code[i + 5] == 0xe8:
                cands.add(int.from_bytes(code[i + 1:i + 5], 'little'))
        if len(cands) == 1:
            sizes[cls] = cands.pop()
        else:
            unclear[cls] = sorted(hex(c) for c in cands)
    return sizes, unclear


def class_supers(m):
    """class -> superclass: the gMetaClass the constructor loads into rdx (lea of a local one; mov through a GOT word
    the linker binds with an external relocation; or an external relocation on the displacement itself)."""
    out = {}
    for cls, v in metaclass_ctors(m):
        code = m.d[m.fo(v):m.fo(v) + 96]
        for i in range(len(code) - 7):
            if code[i] == 0x48 and code[i + 1] in (0x8d, 0x8b) and code[i + 2] == 0x15:
                disp = v + i + 3
                tgt = v + i + 7 + struct.unpack_from('<i', code, i + 3)[0]
                if disp in m.extrel:
                    sym = m.extrel[disp]
                elif code[i + 1] == 0x8d:
                    sym = m.by_addr.get(tgt)
                else:
                    sym = m.got_target(tgt)
                mm = re.match(r'__ZN(\d+)(\w+)10gMetaClassE$', sym or '')
                if mm and len(mm.group(2)) == int(mm.group(1)):
                    out[cls] = mm.group(2)
                break
    return out


# ---- DWARF (llvm-dwarfdump text output) ----

DIE_RE = re.compile(r'^0x[0-9a-f]+:( *)(DW_TAG_\w+|NULL)')
ATTR_RE = re.compile(r'^\s+(DW_AT_\w+)\s+\((.*)\)\s*$')


def dwarf_dies(text):
    """A list of top-level DIE trees: {'tag', 'attrs', 'children'}."""
    roots, stack = [], []
    cur = None
    for line in text.splitlines():
        m = DIE_RE.match(line)
        if m:
            depth = len(m.group(1))
            if m.group(2) == 'NULL':
                cur = None
                continue
            die = {'tag': m.group(2), 'attrs': {}, 'children': [], 'depth': depth}
            while stack and stack[-1]['depth'] >= depth:
                stack.pop()
            (stack[-1]['children'] if stack else roots).append(die)
            stack.append(die)
            cur = die
            continue
        a = ATTR_RE.match(line)
        if a and cur is not None:
            cur['attrs'][a.group(1)] = a.group(2)
    return roots


def attr_str(die, k):
    v = die['attrs'].get(k)
    if v is None:
        return None
    m = re.search(r'"(.*)"', v)
    return m.group(1) if m else v


def attr_int(die, k):
    v = die['attrs'].get(k)
    if v is None:
        return None
    m = re.search(r'(0x[0-9a-fA-F]+|\d+)', v)
    return int(m.group(1), 0) if m else None


def dwarf_class(dsym, name):
    """The defining DIE of class `name` in one dSYM (x86_64 slice), as fields, size and virtuals."""
    r = subprocess.run(['llvm-dwarfdump', '--arch=x86_64', '--name=' + name, '-c', dsym],
                       capture_output=True, text=True)
    if r.returncode:
        return None

    def walk(ds):
        for d in ds:
            yield d
            yield from walk(d['children'])
    best = None
    for d in walk(dwarf_dies(r.stdout)):
        if d['tag'] in ('DW_TAG_class_type', 'DW_TAG_structure_type') and attr_str(d, 'DW_AT_name') == name \
                and 'DW_AT_declaration' not in d['attrs'] and 'DW_AT_byte_size' in d['attrs']:
            best = d
            break
    if best is None:
        return None
    fields, virtuals = [], {}
    for c in best['children']:
        if c['tag'] == 'DW_TAG_inheritance':
            fields.append({'name': '<base>', 'type': attr_str(c, 'DW_AT_type'),
                           'offset': attr_int(c, 'DW_AT_data_member_location')})
        elif c['tag'] == 'DW_TAG_member' and 'DW_AT_data_member_location' in c['attrs'] or \
                c['tag'] == 'DW_TAG_member' and 'DW_AT_data_bit_offset' in c['attrs']:
            f = {'name': attr_str(c, 'DW_AT_name'), 'type': attr_str(c, 'DW_AT_type')}
            if 'DW_AT_data_bit_offset' in c['attrs']:
                bo = attr_int(c, 'DW_AT_data_bit_offset')
                f['offset'] = bo // 8
                f['bit_offset'] = bo
            else:
                f['offset'] = attr_int(c, 'DW_AT_data_member_location')
            if 'DW_AT_bit_size' in c['attrs']:
                f['bit_size'] = attr_int(c, 'DW_AT_bit_size')
            acc = re.search(r'DW_ACCESS_(\w+)', c['attrs'].get('DW_AT_accessibility', ''))
            f['access'] = acc.group(1) if acc else ('private' if best['tag'] == 'DW_TAG_class_type' else 'public')
            fields.append(f)
        elif c['tag'] == 'DW_TAG_subprogram' and 'DW_AT_vtable_elem_location' in c['attrs']:
            slot = attr_int(c, 'DW_AT_vtable_elem_location')
            ln = attr_str(c, 'DW_AT_linkage_name')
            virtuals[str(slot)] = {'linkage': ('_' + ln) if ln else None, 'name': attr_str(c, 'DW_AT_name'),
                                   'ret': attr_str(c, 'DW_AT_type') or 'void'}
    return {'dwarf_size': hex(attr_int(best, 'DW_AT_byte_size')), 'fields': fields, 'virtuals': virtuals}


def main():
    args = sys.argv[1:]
    if len(args) < 3:
        raise SystemExit(__doc__)
    root, build, out = args[:3]
    dmg = args[args.index('--dmg') + 1] if '--dmg' in args else None
    binaries = {}

    def open_bin(rel):
        p = os.path.join(root, rel)
        binaries[rel] = sha256(p)
        return km.MachO(p)

    fam_rel = kext_binary(root, 'IOAcceleratorFamily2')
    fam = open_bin(fam_rel)
    kern = open_bin('System/Library/Kernels/kernel')
    iog = open_bin(kext_binary(root, 'IOGraphicsFamily'))
    drivers = []
    for k in sorted(glob.glob(os.path.join(root, EXT, '*.kext'))):
        name = os.path.basename(k)[:-5]
        if re.search(DRIVER_RE, name) and kext_binary(root, name):
            drivers.append((name, open_bin(kext_binary(root, name))))

    vt = km.vtables(fam)
    ext = fam.exported()
    sizes, unclear = class_sizes(fam)
    supers = {}
    for _, m in [('IOAcceleratorFamily2', fam)] + drivers:
        supers.update(class_supers(m))
    impl_vt = {}
    for bundle, m in [('IOAcceleratorFamily2', fam)] + drivers:
        for cls, sl in km.vtables(m).items():
            impl_vt[re.sub(r'^\d+', '', cls)] = (bundle, sl)

    supers_all = dict(supers)
    for r, sup in ic.ROOT_SUPER.items():
        supers_all.setdefault(r, sup)

    def chain(c):
        o = []
        while c in supers_all and c not in o:
            o.append(c); c = supers_all[c]
        return o + [c]

    # roots: the kernel and IOGraphicsFamily keep every symbol in the KDK, so each slot has its own name
    dsyms = {'com.apple.kernel': os.path.join(root, 'System/Library/Kernels/kernel.dSYM/Contents/Resources/DWARF/kernel'),
             'com.apple.iokit.IOGraphicsFamily':
                 os.path.join(root, EXT, 'IOGraphicsFamily.kext.dSYM/Contents/Resources/DWARF/IOGraphicsFamily')}
    use_dwarf = '--no-dwarf' not in args
    roots = {}
    for bundle, r in ic.ROOTS:
        m = kern if bundle == 'com.apple.kernel' else iog
        sl = km.vtables(m, [r]).get('%d%s' % (len(r), r))
        if not sl:
            raise SystemExit('no vtable for root %s' % r)
        rs = class_sizes(m)[0].get(r)
        roots[r] = {'bundle': bundle, 'super': ic.ROOT_SUPER.get(r), 'size': hex(rs) if rs else None,
                    'slots': [{'i': i, 'name': s['name'], 'seen_as': None} for i, s in enumerate(sl)]}
        if use_dwarf and os.path.isfile(dsyms[bundle]):
            dw = dwarf_class(dsyms[bundle], r)
            if dw:
                roots[r].update(dw)

    classes = {}
    for b in ic.BASES + ic.INTERMEDIATE:
        slots = vt.get('%d%s' % (len(b), b))
        if slots is None:
            raise SystemExit('no vtable for %s' % b)
        rows = [{'i': s['slot'], 'name': s['name'], 'pure': s['name'] == '___cxa_pure_virtual',
                 'exported': ext.get(s['name'], True)} for s in slots]
        for r in rows:
            if not r['pure']:
                continue
            owner = b
            for a in chain(b)[1:]:
                fv = vt.get('%d%s' % (len(a), a))
                if fv is None or r['i'] >= len(fv):
                    break
                owner = a
            r['owner'] = owner
            seen = {}
            for cls, (bundle, sl) in impl_vt.items():
                if owner not in chain(cls)[1:] or r['i'] >= len(sl):
                    continue
                for c in chain(cls):
                    meth = ic.method_of(sl[r['i']]['name'], c)
                    if meth:
                        seen.setdefault(meth, []).append(('%s (%s)' % (cls, bundle), sl[r['i']]['name']))
                        break
            if len(seen) == 1:
                r['impl_method'] = next(iter(seen))
                hits = sorted(next(iter(seen.values())))
                r['impl_seen_in'] = [h[0] for h in hits][:4]
                r['impl_symbol'] = hits[0][1]
            elif seen:
                r['impl_conflict'] = {k: sorted(h[0] for h in v)[:3] for k, v in seen.items()}
        need = ['__ZN%d%s10gMetaClassE' % (len(b), b), '__ZN%d%sC2EPK11OSMetaClass' % (len(b), b),
                '__ZN%d%sD2Ev' % (len(b), b), '__ZTV%d%s' % (len(b), b)]
        classes[b] = {'size': hex(sizes[b]) if b in sizes else None, 'super_chain': chain(b)[1:], 'slots': rows,
                      'kind': 'base' if b in ic.BASES else 'intermediate',
                      'link_symbols': {n: ('exported' if ext.get(n) else 'missing' if n not in ext else 'private')
                                       for n in need}}
    private = sorted({s['name'] for c in classes.values() for s in c['slots'] if not s['exported']})
    doc = {'build': build, 'family': FAMILY, 'source': 'kdk',
           'family_version': kext_version(root, 'IOAcceleratorFamily2')}
    if dmg:
        doc['kdk_dmg'] = os.path.basename(dmg)
        doc['kdk_dmg_sha256'] = sha256(dmg)
    doc.update({'binaries': dict(sorted(binaries.items())), 'classes': classes, 'private_slot_methods': private,
                'sizes_all': {k: hex(v) for k, v in sorted(sizes.items())}, 'sizes_unclear': unclear,
                'supers': dict(sorted(supers.items())), 'roots': roots})
    json.dump(doc, open(out, 'w'), indent=None, separators=(',', ':'))
    print('%s (KDK, IOAcceleratorFamily2 %s): %d classes, %d private slot methods, %d sizes (%d unclear)' %
          (build, doc['family_version'], len(classes), len(private), len(sizes), len(unclear)))
    for b in ic.BASES + ic.INTERMEDIATE:
        c = classes[b]
        pure = [s for s in c['slots'] if s['pure']]
        print('  %-28s size %-7s slots %3d pure %2d (named %2d) private %2d  <- %s' % (
              b, c['size'], len(c['slots']), len(pure), sum('impl_method' in s for s in pure),
              sum(not s['exported'] for s in c['slots']), ' <- '.join(c['super_chain'])))
    print('roots: ' + ', '.join('%s %d %s%s' % (r, len(v['slots']), v['size'],
                                                ' (DWARF %s, %d fields)' % (v['dwarf_size'], len(v['fields']))
                                                if 'fields' in v else '') for r, v in roots.items()))
    # DWARF cross-check: each virtual a root declares sits, in DWARF, at the slot whose vtable word names it. Expected
    # differences: the destructor (DWARF names the unified D4, the vtable D1), a pure slot (the vtable holds
    # ___cxa_pure_virtual, DWARF the method), and a reserved padding slot the newer headers gave a method (DWARF names
    # the method, the kernel binary still the _RESERVED symbol: OSMetaClassBase 12 = Dispatch(IORPC)).
    tally = {'same': 0, 'dtor': 0, 'pure': 0, 'reserved': 0}
    for r, v in roots.items():
        for s, x in sorted(v.get('virtuals', {}).items(), key=lambda kv: int(kv[0])):
            i = int(s)
            got = v['slots'][i]['name'] if i < len(v['slots']) else None
            if not x['linkage']:
                continue
            if got == x['linkage']:
                tally['same'] += 1
            elif re.search(r'D4Ev$', x['linkage']) and re.search(r'D1Ev$', got or ''):
                tally['dtor'] += 1
            elif got == '___cxa_pure_virtual':
                tally['pure'] += 1
            elif '_RESERVED' in (got or ''):
                tally['reserved'] += 1
                print('DWARF names reserved slot %s %d: %s (vtable %s)' % (r, i, x['linkage'], got))
            else:
                print('DWARF/vtable MISMATCH: %s slot %d DWARF %s vtable %s' % (r, i, x['linkage'], got))
        if v.get('dwarf_size') and v['size'] and v['dwarf_size'] != v['size']:
            print('DWARF/MetaClass size MISMATCH: %s %s vs %s' % (r, v['dwarf_size'], v['size']))
    if any('virtuals' in v for v in roots.values()):
        print('DWARF virtuals of the roots vs their vtables: %s' % ', '.join('%s %d' % kv for kv in tally.items()))
    bad = ['%s %s' % (n, st) for c in classes.values() for n, st in c['link_symbols'].items() if st != 'exported']
    print('link symbols not exported: %s' % (bad or 'none'))


if __name__ == '__main__':
    main()
