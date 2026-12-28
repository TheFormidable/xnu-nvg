#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""gen_family_headers.py TABLE.json OUT.h

NVGA-D2 / fase A2: the C++ declarations NVGAccelerator compiles against, generated from the interoperability table that
iofam_contract.py read out of one macOS build's kernel collections. Nothing here is copied from Apple or from the reference driver:
every class, slot and size comes from the table.

For each IOAcceleratorFamily2 class NVGA subclasses (and every family class between it and the kernel root) the header
declares, in the class that introduces them and in slot order, the virtual methods of that class's vtable; it also
declares every override the family makes, so that a slot NVGA does not override still resolves to the family's
implementation and never to an ancestor's. Sizes are enforced with an opaque tail and a static_assert.

  - Names and parameter lists are the demangled vtable symbols, verbatim. Itanium mangling does not record return
    types: a method whose return type is not in ROOT_RET is declared returning nvga_ret_t (uint64_t). On x86_64 SysV an
    integer, pointer, bool or void result all travel in rax, so this is ABI-exact for them; a float or by-value struct
    result would not be, and none of the slots NVGA implements is one (risk 6, §9 of the design).
  - A pure slot no Apple class names (IOAccelLegacySurface 327 and 333 on 25G342) is declared with a placeholder name;
    NVGA must override it (its mangled name is then NVGA's own and never needs to link).
  - Slots whose family symbol is not exported get, per base class, a NVGA_IOFAM_FORWARD_<Base> macro with overrides that
    call Base::method(...). With -fapple-kext a qualified call goes through Base's exported vtable (__ZTV<Base>), so the
    private symbol is never referenced (D-A2 of the design).

With -DNVGA_HOST_STUBS=1 the header also declares the kernel roots (OSMetaClassBase .. IOUserClient, IOAccelerator) from
the same table, so the layout can be compiled and checked in the cloud without the macOS SDK (check_vtable_obj.py).
Without it the roots come from the SDK's Kernel.framework and their sizes are static_assert'ed against the table.
"""
import json, re, subprocess, sys

ROOT_ORDER = ['OSMetaClassBase', 'OSObject', 'IORegistryEntry', 'IOService', 'IOUserClient', 'IOAccelerator']
SDK_ROOTS = ROOT_ORDER[:5]          # the SDK declares these; IOAccelerator (IOGraphicsFamily) has no public header

# Return types of root methods the family overrides (xnu's public IOKit headers). The SDK build checks each one: a
# wrong type is a compile error ("conflicting return type"), never a silent ABI break.
ROOT_RET = {
    '11clientCloseEv': 'IOReturn', 'K11getWorkLoopEv': 'IOWorkLoop *', '12didTerminateEP9IOServicejPb': 'bool',
    '12requestProbeEj': 'IOReturn', '12updateReportEP19IOReportChannelListjPvS2_': 'IOReturn',
    '13connectClientEP12IOUserClient': 'IOReturn', '13newUserClientEP4taskPvjPP12IOUserClient': 'IOReturn',
    '13setPropertiesEP8OSObject': 'IOReturn',
    '14externalMethodEjP25IOExternalMethodArgumentsP24IOExternalMethodDispatchP8OSObjectPv': 'IOReturn',
    'K14getRetainCountEv': 'int', '15configureReportEP19IOReportChannelListjPvS2_': 'IOReturn',
    '16requestTerminateEP9IOServicej': 'bool', '19clientMemoryForTypeEjPjPP18IOMemoryDescriptor': 'IOReturn',
    '26getTargetAndMethodForIndexEPP9IOServicej': 'IOExternalMethod *', '4freeEv': 'void', '4initEv': 'bool',
    '4stopEP9IOService': 'void', '5startEP9IOService': 'bool', '6attachEP9IOService': 'bool', 'K6retainEv': 'void',
    '7messageEjP9IOServicePv': 'IOReturn', 'K7releaseEv': 'void', '8finalizeEj': 'bool', '9terminateEj': 'bool',
    'K7releaseEi': 'void', '6detachEP9IOService': 'void', '5probeEP9IOServicePi': 'IOService *',
}
# Methods OSDeclareDefaultStructors declares itself (destructor pair, getMetaClass).
MACRO_METHODS = {'D0Ev', 'D1Ev', 'K12getMetaClassEv'}

# Types passed by value: they need a complete type of the right size (pointers and references do not).
BYVALUE = {
    'eLockType': 'enum eLockType : int {};', 'eDoSwap': 'enum eDoSwap : int {};',
    'eIOAccelSurfaceShapeBits': 'enum eIOAccelSurfaceShapeBits : int {};',
    'IOAccelStereoMode': 'enum IOAccelStereoMode : int {};',
    'eIOAccelCommandQueuePriority': 'enum eIOAccelCommandQueuePriority : int {};',
}
SDK_BYVALUE = {'IORPC'}             # declared by the SDK (IOKit/IORPC.h); the host stub gives its 24-byte layout
BUILTIN = {'void', 'bool', 'char', 'short', 'int', 'long', 'unsigned', 'signed', 'const', 'volatile', 'float', 'double'}
# C++ classes among SDK_TYPES (forward-declared as class in both modes; the rest are C structs or typedefs).
SDK_CLASSES = {'OSArray', 'OSCollection', 'OSDictionary', 'OSSerialize', 'OSSet', 'OSString', 'OSSymbol', 'OSMetaClass',
               'IOMemoryDescriptor', 'IOBufferMemoryDescriptor', 'IOPCIDevice', 'IOPowerConnection', 'IORangeAllocator',
               'IOWorkLoop', 'IOFramebuffer', 'IOSurface', 'IORegistryPlane'}
# Types the SDK declares (class or struct); in host mode they are forward-declared.
SDK_TYPES = {'OSMetaClassBase', 'OSMetaClass', 'OSObject', 'OSArray', 'OSCollection', 'OSDictionary', 'OSSerialize',
             'OSSet', 'OSString', 'OSSymbol', 'IORegistryEntry', 'IORegistryPlane', 'IOService', 'IOUserClient',
             'IOMemoryDescriptor', 'IOBufferMemoryDescriptor', 'IOPCIDevice', 'IOPMPowerState', 'IOPowerConnection',
             'IORangeAllocator', 'IOExternalMethodArguments', 'IOExternalMethodDispatch', 'IOReportChannelList',
             'task', 'ipc_port', 'semaphore', 'IORPC', 'IOWorkLoop', 'IOExternalMethod', 'IOFramebuffer', 'IOSurface'}


def demangle(names):
    out = subprocess.run(['c++filt', '-_'], input='\n'.join(names), capture_output=True, text=True, check=True).stdout
    return out.splitlines()


def method_part(mangled, cls):
    for k in ('', 'K'):
        pre = '__ZN%s%d%s' % (k, len(cls), cls)
        if mangled and mangled.startswith(pre):
            return k + mangled[len(pre):]
    return None


def any_method_part(mangled):
    m = re.match(r'__ZN(K?)(\d+)', mangled or '')
    return m.group(1) + mangled[len(m.group(0)) + int(m.group(2)):] if m else None


def split_params(p):
    out, depth, cur = [], 0, ''
    for ch in p:
        if ch in '(<':
            depth += 1
        elif ch in ')>':
            depth -= 1
        if ch == ',' and depth == 0:
            out.append(cur.strip()); cur = ''
        else:
            cur += ch
    if cur.strip():
        out.append(cur.strip())
    return [] if out == ['void'] else out


def with_name(ptype, name):
    """Put a parameter name into a demangled type: 'int (*)(OSObject*)' -> 'int (*a0)(OSObject*)'."""
    if '(*)' in ptype:
        return ptype.replace('(*)', '(*%s)' % name, 1)
    if '(&)' in ptype:
        return ptype.replace('(&)', '(&%s)' % name, 1)
    return '%s %s' % (ptype, name)


class Gen:
    def __init__(self, table):
        self.t = table
        self.cls = {}      # name -> {'super', 'size', 'names' [slot -> mangled or None], 'pure' set, 'impl' {slot: mpart}}
        for r in ROOT_ORDER:
            v = table['roots'][r]
            self.cls[r] = {'super': v['super'], 'size': v['size'], 'root': True,
                           'names': [x['name'] or x['seen_as'] for x in v['slots']], 'pure': set(), 'impl': {},
                           'private': set()}
        for k, r in enumerate(ROOT_ORDER):   # a root's pure slot is named by the first root below it that implements it
            v = self.cls[r]
            for i, n in enumerate(v['names']):
                if n == '___cxa_pure_virtual':
                    sub = next(self.cls[x]['names'][i] for x in ROOT_ORDER[k + 1:]
                               if r in self.chain(x) and self.cls[x]['names'][i] != '___cxa_pure_virtual')
                    v['pure'].add(i)
                    v['impl'][i] = sub
        # A reserved padding slot a newer kernel gave a method (OSMetaClassBase slot 12 is Dispatch(IORPC) as soon as
        # OSObject overrides it): the stub declares it under that method's name. Host stubs only; the SDK decides on Mac.
        for k, r in enumerate(ROOT_ORDER):
            v = self.cls[r]
            for i, n in enumerate(v['names']):
                if '_RESERVED' in (n or ''):
                    sub = next((self.cls[x]['names'][i] for x in ROOT_ORDER[k + 1:]
                                if r in self.chain(x) and i < len(self.cls[x]['names'])
                                and '_RESERVED' not in (self.cls[x]['names'][i] or '')), None)
                    if sub:
                        v['names'][i] = sub
        for b, v in table['classes'].items():
            chain = v['super_chain']
            self.cls[b] = {'super': chain[0], 'size': v['size'], 'root': False,
                           'names': [s['name'] for s in v['slots']],
                           'pure': {s['i'] for s in v['slots'] if s['pure']},
                           'impl': {s['i']: s['impl_symbol'] for s in v['slots'] if s.get('impl_symbol')},
                           'private': {s['i'] for s in v['slots'] if not s['exported']}}
        self.missing_ret = set()
        keys = sorted(ROOT_RET)
        dms = demangle(['__ZN%s1X%s' % ('K' if k.startswith('K') else '', k.lstrip('K')) for k in keys])
        self.root_ret = {dm.split('::', 1)[1]: ROOT_RET[k] for k, dm in zip(keys, dms)}
        self.types = set()
        self.ret_checked = self.check_root_ret()

    def check_root_ret(self):
        """A7: a table made from a KDK carries the roots' virtuals from the kernel's DWARF, return types included. Every
        ROOT_RET entry a root declares there must agree with it (a disagreement is an error, not a guess)."""
        n = 0
        norm = lambda x: re.sub(r'\s+', '', x)
        for r in ROOT_ORDER:
            for slot, x in self.t['roots'][r].get('virtuals', {}).items():
                mp = method_part(x.get('linkage'), r)
                if mp in ROOT_RET:
                    if norm(ROOT_RET[mp]) != norm(x['ret']):
                        raise SystemExit('ROOT_RET %s: %s, the DWARF of %s says %s' % (mp, ROOT_RET[mp], r, x['ret']))
                    n += 1
        return n

    def chain(self, c):
        out = []
        while c:
            out.append(c); c = self.cls[c]['super']
        return out

    def introducer(self, c, i):
        top = c
        for a in self.chain(c)[1:]:
            if i < len(self.cls[a]['names']):
                top = a
        return top

    def slot_method(self, c, i):
        """(full symbol, method part, how) of slot i as class c declares it, or None when c neither introduces nor
        overrides it. The symbol is demangled whole: a substitution such as S_ refers to the symbol's own class."""
        n = self.cls[c]['names'][i]
        intro = self.introducer(c, i)
        if i in self.cls[c]['pure']:
            if intro != c:
                return None
            if i in self.cls[c]['impl']:
                sym = self.cls[c]['impl'][i]
                return sym, any_method_part(sym), 'pure'
            return None, 'nvga_unnamed_slot%d' % i, 'pure-unnamed'
        mp = method_part(n, c)
        if mp is not None:
            return n, mp, 'new' if intro == c else 'override'
        if self.cls[c]['root'] and intro == c:   # a root slot whose name is an ancestor's: c introduces it
            mp = any_method_part(n)
            if mp is None:
                raise SystemExit('%s slot %d: no name' % (c, i))
            return n, mp, 'new'
        return None

    def ret_type(self, sig, c, i, how):
        intro = self.introducer(c, i)
        if self.cls[intro]['root']:
            if sig in self.root_ret:
                return self.root_ret[sig]
            if how == 'override' and not self.cls[c]['root']:
                self.missing_ret.add(sig)
        return 'nvga_ret_t'

    def parse(self, c, i, sym):
        dm = demangle([sym])[0]
        m = re.match(r'[A-Za-z_][A-Za-z_0-9]*::(~?[A-Za-z_][A-Za-z_0-9]*)\((.*)\)( const)?$', dm)
        if not m:
            raise SystemExit('%s slot %d: cannot parse %s' % (c, i, dm))
        name, params = m.group(1), split_params(m.group(2))
        for p in params:
            for ident in re.findall(r'[A-Za-z_][A-Za-z_0-9]*', p):
                if ident not in BUILTIN:
                    self.types.add(ident)
            base = re.sub(r'\b(const|volatile)\b', '', p).strip()
            if re.fullmatch(r'[A-Za-z_][A-Za-z_0-9]*', base) and base not in BUILTIN and \
                    base not in BYVALUE and base not in SDK_BYVALUE:
                raise SystemExit('%s slot %d: %s passes %s by value; add it to BYVALUE' % (c, i, name, base))
        return name, params, bool(m.group(3)), '%s(%s)%s' % (name, ', '.join(params), ' const' if m.group(3) else '')

    def decl(self, c, i, sym, mp, how):
        if how == 'pure-unnamed':
            return ('virtual nvga_ret_t %s(void *, void *, void *, void *, uint64_t, uint64_t, uint64_t, uint64_t) = 0;'
                    % mp)
        name, params, const, sig = self.parse(c, i, sym)
        s = 'virtual %s %s(%s)%s' % (self.ret_type(sig, c, i, how), name, ', '.join(params), ' const' if const else '')
        # 'override' makes the compiler prove the slot is the ancestor's (a wrong signature is an error, not a new slot)
        return s + (' = 0;' if how == 'pure' else ' override;' if how == 'override' else ';')

    def class_body(self, c):
        v = self.cls[c]
        lines = []
        for i in range(len(v['names'])):
            sm = self.slot_method(c, i)
            if not sm:
                continue
            sym, mp, how = sm
            if c == 'OSMetaClassBase' and mp == 'K12getMetaClassEv':
                lines.append('    %-110s // %3d pure' % ('virtual const OSMetaClass *getMetaClass() const = 0;', i))
                continue
            if mp in MACRO_METHODS:
                continue
            d = self.decl(c, i, sym, mp, how)
            lines.append('    %-110s // %3d %s%s' % (d, i, how, ' private' if i in v['private'] else ''))
        return lines

    def pures(self, b):
        """Declarations of every slot still pure in base b, for the NVGA class to define (NVGA_IOFAM_PURE_<Base>)."""
        out = []
        for i in sorted(self.cls[b]['pure']):
            intro = self.introducer(b, i)
            sm = self.slot_method(intro, i)
            sym, mp, how = sm
            d = self.decl(intro, i, sym, mp, how)
            d = d.replace('virtual ', '', 1).replace(' = 0;', ' override;')
            out.append('    %s /* slot %d */' % (d, i))
        return out

    def forwarders(self, b):
        """Overrides for the private (non-exported) slots of base b, calling b::method through b's vtable."""
        out = []
        for i in sorted(self.cls[b]['private']):
            n = self.cls[b]['names'][i]
            owner = next(a for a in self.chain(b) if method_part(n, a) is not None)
            mp = method_part(n, owner)
            name, params, const, sig = self.parse(b, i, n)
            ret = self.ret_type(sig, owner, i, 'override')
            args = ', '.join(with_name(p, 'a%d' % k) for k, p in enumerate(params))
            call = '%s::%s(%s)' % (b, name, ', '.join('a%d' % k for k in range(len(params))))
            out.append('    %s %s(%s)%s override { return %s; } /* slot %d */' %
                       (ret, name, args, ' const' if const else '', call, i))
        return out

    def emit(self):
        t = self.t
        fam = [b for b in t['classes']]
        order = []
        def visit(c):
            if c in order or self.cls[c]['root']:
                return
            visit(self.cls[c]['super']); order.append(c)
        for b in fam:
            visit(b)
        bodies = {c: self.class_body(c) for c in ROOT_ORDER + order}
        if self.missing_ret:
            raise SystemExit('ROOT_RET lacks the return type of root methods the family overrides: %s' %
                             sorted(self.missing_ret))
        fwd = {b: self.forwarders(b) for b in t['classes'] if t['classes'][b]['kind'] == 'base'}
        pur = {b: self.pures(b) for b in t['classes'] if t['classes'][b]['kind'] == 'base'}
        own = set(ROOT_ORDER + order)
        fwd_types = self.types - own - SDK_TYPES - set(BYVALUE)
        o = []
        w = o.append
        w('// GENERATED by kernel/accel/tools/gen_family_headers.py from interop/iofam2-%s.json. Do not edit.' % t['build'])
        w('// SPDX-License-Identifier: GPL-3.0-only')
        if 'system_kc_sha256' in t:   # A2: read out of the Mac's kernel collections (iofam_contract.py)
            src = 'system KC sha256 %s...' % t['system_kc_sha256'][:16]
        else:                          # A7: read out of the build's Kernel Debug Kit (kdk_contract.py)
            src = 'KDK %s sha256 %s...' % (t.get('kdk_dmg', '?'), t.get('kdk_dmg_sha256', '?')[:16])
        w('// IOAcceleratorFamily2 %s as seen by NVGAccelerator on macOS %s (%s).' %
          (t.get('family_version', '487.4.4'), t['build'], src))
        w('#pragma once')
        w('#define NVGA_IOFAM_BUILD "%s"' % t['build'])
        w('#if NVGA_HOST_STUBS')
        w('#include <stdint.h>')
        w('#include <stddef.h>')
        w('typedef int IOReturn;')
        w('typedef unsigned int IOOptionBits;')
        w('typedef int SInt32;')
        for ty in sorted(SDK_TYPES - set(ROOT_ORDER) - {'IORPC'}):
            w('%s %s;' % ('class' if ty in SDK_CLASSES else 'struct', ty))
        for r in ROOT_ORDER:
            w('class %s;' % r)
        w('struct IORPC { void *message; void *reply; uint32_t sendSize; uint32_t replySize; };')
        w('#define OSDeclareDefaultStructors(c) public: c(const OSMetaClass *); virtual ~c(); '
          'virtual const OSMetaClass *getMetaClass() const override; private:')
        w('typedef uint64_t nvga_ret_t;')
        for r in ROOT_ORDER:
            self._emit_class(w, r, bodies[r], host_root=True)
        w('#else  /* the macOS SDK (Kernel.framework) declares the roots */')
        w('#include <IOKit/IOService.h>')
        w('#include <IOKit/IOUserClient.h>')
        w('typedef uint64_t nvga_ret_t;')
        # classes the family's signatures name that IOService.h and IOUserClient.h do not declare
        for ty in sorted(SDK_CLASSES & self.types):
            w('class %s;' % ty)
        for r in SDK_ROOTS:
            if self.cls[r]['size']:
                w('static_assert(sizeof(%s) == %s, "%s differs from macOS %s");' % (r, self.cls[r]['size'], r, t['build']))
        self._emit_class(w, 'IOAccelerator', bodies['IOAccelerator'], host_root=False)
        w('#endif')
        w('')
        for ty in sorted(fwd_types):
            w('struct %s;' % ty)
        for ty, d in sorted(BYVALUE.items()):
            w(d)
        for c in order:
            w('class %s;' % c)
        for c in order:
            self._emit_class(w, c, bodies[c], host_root=False)
        w('')
        w('// Overrides for the slots whose family symbol is not exported (D-A2): put the macro of the direct base in')
        w('// the NVGA class. Requires -fapple-kext (Base::m() then loads the slot from __ZTV<Base>).')
        for b, lines in fwd.items():
            if lines:
                w('#define NVGA_IOFAM_FORWARD_%s \\' % b)
                w(' \\\n'.join(lines))
            else:
                w('#define NVGA_IOFAM_FORWARD_%s' % b)
            w('')
        w('// The slots still pure in each base: the NVGA class declares them with this macro and defines every one.')
        for b, lines in pur.items():
            w('#define NVGA_IOFAM_PURE_%s%s' % (b, ' \\' if lines else ''))
            if lines:
                w(' \\\n'.join(lines))
            w('')
        self._emit_layout(w, order)
        return '\n'.join(o) + '\n'

    def _emit_layout(self, w, order):
        """A6, the layout guard (kext/nvga_layout.cpp): what probe() compares with the running kernel before NVGA attaches.
        Plain constants only (no sizeof, no class), so the host test of the guard (host/test_nvga_layout.cpp) uses the very
        same rows without the SDK. Every class NVGA's layer was generated with, from IOService up: its name, the base it
        has in this table, its size and its vtable's slot count (header words not counted). The vtables are those of the
        family classes whose vtable this kext may read: exported (every base of the table), checked here."""
        t = self.t
        rows = ['IOService', 'IOUserClient', 'IOAccelerator'] + order
        w('// A6 layout guard (kext/nvga_layout.cpp): X(class, base, size, vtable slots) for every class of the layer, as')
        w('// macOS %s registers it. probe() refuses to attach if the running kernel says another size for any of them.' %
          t['build'])
        w('#define NVGA_IOFAM_LAYOUT_ROWS(X) \\')
        lines = []
        for c in rows:
            v = self.cls[c]
            lines.append('    X(%s, %s, %s, %d)' % (c, v['super'], v['size'], len(v['names'])))
        w(' \\\n'.join(lines))
        w('')
        w('// X(class, vtable symbol, vtable slots): the vtables the guard reads (length and slots, below):')
        w('// IOService for calibration, and every family base of the table; all of them exported.')
        w('#define NVGA_IOFAM_LAYOUT_VTABLES(X) \\')
        lines = ['    X(IOService, "__ZTV9IOService", %d)' % len(self.cls['IOService']['names'])]
        for c, v in t['classes'].items():
            if v['kind'] != 'base':
                continue
            sym = '__ZTV%d%s' % (len(c), c)
            if v['link_symbols'].get(sym) != 'exported':
                raise SystemExit('%s is not exported: the layout guard may not read it' % sym)
            lines.append('    X(%s, "%s", %d)' % (c, sym, len(self.cls[c]['names'])))
        w(' \\\n'.join(lines))
        w('')
        self._emit_slots(w)

    def _emit_slots(self, w):
        """What each exported slot of those vtables holds: the guard compares the running family's slot with the address
        of the symbol the table has there, so a method moved, inserted or overridden differently is found. A private
        slot's function cannot be named from a kext and is not compared."""
        t = self.t
        tables = [('IOService', t['roots']['IOService']['slots'])]
        tables += [(c, v['slots']) for c, v in t['classes'].items() if v['kind'] == 'base']
        syms, rows = {}, []
        for vt, (_, slots) in enumerate(tables):   # same order as NVGA_IOFAM_LAYOUT_VTABLES
            for i, x in enumerate(slots):
                name = x.get('name')
                if vt == 0 and name and name.startswith('__ZN9IOServiceD'):
                    continue   # not in the public KPIs (check_kpi.py): IOService's destructors are not compared
                if name and x.get('exported', True):
                    rows.append((vt, x.get('i', i), syms.setdefault(name, len(syms))))
        w('// X(n, symbol): the symbols the slot rows below name.')
        w('#define NVGA_IOFAM_SLOT_SYMS(X) \\')
        w(' \\\n'.join('    X(%d, "%s")' % (n, s) for s, n in syms.items()))
        w('')
        w('// Y(vtable, slot, n): vtable counts in NVGA_IOFAM_LAYOUT_VTABLES, n in NVGA_IOFAM_SLOT_SYMS.')
        w('#define NVGA_IOFAM_SLOT_ROWS(Y) \\')
        w(' \\\n'.join('    Y(%d, %d, %d)' % r for r in rows))
        w('')

    def _emit_class(self, w, c, body, host_root):
        v = self.cls[c]
        sup = v['super']
        w('')
        w('class %s%s {' % (c, (' : public %s' % sup) if sup else ''))
        if c == 'OSMetaClassBase':
            w('public:')
            w('    virtual ~OSMetaClassBase();')
        else:
            w('    OSDeclareDefaultStructors(%s)' % c)
        w('public:')
        for l in body:
            w(l)
        if v['size'] and sup:
            w('private:')
            w('    uint8_t _nvga_opaque_%s[%s - sizeof(%s)];' % (c, v['size'], sup))
        w('};')
        if v['size']:
            w('static_assert(sizeof(%s) == %s, "%s size on macOS %s");' % (c, v['size'], c, self.t['build']))


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    g = Gen(json.load(open(sys.argv[1])))
    text = g.emit()
    open(sys.argv[2], 'w').write(text)
    print('%s: %d lines%s' % (sys.argv[2], text.count('\n'),
                              ', %d ROOT_RET types agree with DWARF' % g.ret_checked if g.ret_checked else ''))


if __name__ == '__main__':
    main()
