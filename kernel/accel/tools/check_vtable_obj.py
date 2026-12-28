#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""check_vtable_obj.py TABLE.json HEADER.h [--sdk SDK] [--cflags "..."] [--obj OBJ.o --class NVGAX=Base ...]

NVGA-D2 / fase A2: prove, on the compiled object, that each NVGA class's vtable is the family's slot for slot.

Without --obj it writes and compiles a probe: one class per family base, deriving from it with nothing but a destructor
and the base's NVGA_IOFAM_FORWARD_<Base> macro. With --obj it checks the kext's own object file instead, for the
classes named with --class.

For every slot i of the probe's vtable (read from the Mach-O relocations of __ZTV<class>, no disassembly) the symbol
must be the one the interop table holds for the base at slot i, except:
  - destructors (the class's own D1/D0);
  - a slot whose family symbol is not exported: it must be the class's own forwarder (it may never reference the
    private symbol, which no kext can link against);
  - a pure slot: still ___cxa_pure_virtual in the probe (reported, an error with --obj), the class's own in a kext;
  - with --obj, any other override by the class itself (listed).
Also, no undefined symbol of the object may be a family symbol the table marks as not exported.

Host mode (default) compiles with -DNVGA_HOST_STUBS=1 for x86_64-apple-macos; --sdk SDK compiles against
SDK/System/Library/Frameworks/Kernel.framework instead (the Mac batch). Exit status 1 on any error.
"""
import argparse, json, os, re, struct, subprocess, sys, tempfile

HOST_FLAGS = ['-target', 'x86_64-apple-macos13', '-fapple-kext', '-mkernel', '-fno-rtti', '-fno-exceptions',
              '-std=gnu++17', '-O2', '-DNVGA_HOST_STUBS=1', '-Wno-inconsistent-missing-override',
              '-Wno-overloaded-virtual']


def sdk_flags(sdk):
    """The same flags kext/build_kext.sh compiles the kext with."""
    k = os.path.join(sdk, 'System/Library/Frameworks/Kernel.framework/Headers')
    return ['-arch', 'x86_64', '-mmacosx-version-min=13.0', '-mkernel', '-DKERNEL', '-isystem', k, '-std=gnu++17',
            '-fno-rtti', '-fno-exceptions', '-fapple-kext', '-O2', '-Wno-inconsistent-missing-override',
            '-Wno-overloaded-virtual']


class MachO:
    """Just enough of a relocatable x86_64 Mach-O: sections, symbols, relocations."""

    def __init__(self, path):
        d = self.d = open(path, 'rb').read()
        magic, cpu, _, ftype, ncmds = struct.unpack_from('<IiiII', d, 0)
        if magic != 0xfeedfacf or cpu != 0x01000007:
            raise SystemExit('%s: not an x86_64 Mach-O object' % path)
        self.sects, self.syms = [], []
        p = 32
        for _ in range(ncmds):
            cmd, cs = struct.unpack_from('<II', d, p)
            if cmd == 0x19:   # LC_SEGMENT_64
                nsects = struct.unpack_from('<I', d, p + 64)[0]
                for k in range(nsects):
                    q = p + 72 + 80 * k
                    sect = d[q:q + 16].rstrip(b'\0').decode()
                    seg = d[q + 16:q + 32].rstrip(b'\0').decode()
                    addr, size, off, _, reloff, nreloc = struct.unpack_from('<QQIIII', d, q + 32)
                    self.sects.append({'name': '%s,%s' % (seg, sect), 'addr': addr, 'size': size,
                                       'reloff': reloff, 'nreloc': nreloc})
            elif cmd == 0x2:  # LC_SYMTAB
                symoff, nsyms, stroff, _ = struct.unpack_from('<IIII', d, p + 8)
                for i in range(nsyms):
                    strx, typ, sect, desc, val = struct.unpack_from('<IBBHQ', d, symoff + 16 * i)
                    e = d.index(b'\0', stroff + strx)
                    self.syms.append({'name': d[stroff + strx:e].decode(), 'type': typ, 'sect': sect, 'value': val})
            p += cs

    def relocs(self, si):
        s = self.sects[si]
        out = {}
        for k in range(s['nreloc']):
            addr, info = struct.unpack_from('<iI', self.d, s['reloff'] + 8 * k)
            symnum, ext = info & 0xffffff, (info >> 27) & 1
            out[addr] = self.syms[symnum]['name'] if ext else None
        return out

    def vtable(self, cls):
        name = '__ZTV%d%s' % (len(cls), cls)
        sym = next((s for s in self.syms if s['name'] == name and s['type'] & 0x0e == 0x0e), None)
        if sym is None:
            return None
        si = sym['sect'] - 1
        rel = self.relocs(si)
        off = sym['value'] - self.sects[si]['addr']
        out, i = [], 0
        while off + 16 + 8 * i in rel:
            out.append(rel[off + 16 + 8 * i]); i += 1
        return out

    def undefined(self):
        return {s['name'] for s in self.syms if s['type'] & 0x0e == 0 and s['type'] & 1}


def check(obj, pairs, table, strict):
    errors, report = [], []
    private = {s['name'] for c in table['classes'].values() for s in c['slots'] if not s['exported']}
    for cls, base in pairs:
        b = table['classes'][base]
        vt = obj.vtable(cls)
        if vt is None:
            errors.append('%s: no vtable in the object' % cls); continue
        if len(vt) != len(b['slots']):
            errors.append('%s: %d slots, %s has %d' % (cls, len(vt), base, len(b['slots'])))
        mine = ('__ZN%d%s' % (len(cls), cls), '__ZNK%d%s' % (len(cls), cls))
        counts = {'same': 0, 'dtor': 0, 'meta': 0, 'forwarded': 0, 'implemented': 0, 'pure-open': 0, 'nvga': 0}
        for s, got in zip(b['slots'], vt):
            want, i = s['name'], s['i']
            own = got is not None and got.startswith(mine)
            if got == want and s['exported'] and not s['pure']:
                counts['same'] += 1
            elif own and re.search(r'D[01]Ev$', got) and re.search(r'D[01]Ev$', want or ''):
                counts['dtor'] += 1
            elif own and got.endswith('12getMetaClassEv') and (want or '').endswith('12getMetaClassEv'):
                counts['meta'] += 1   # OSDeclareDefaultStructors
            elif not s['exported'] and not s['pure']:
                if own:
                    counts['forwarded'] += 1
                else:
                    errors.append('%s slot %d: private %s is referenced, not forwarded' % (cls, i, want))
            elif s['pure']:
                if own:
                    counts['implemented'] += 1
                elif got == '___cxa_pure_virtual':
                    counts['pure-open'] += 1
                    if strict:
                        errors.append('%s slot %d: pure %s not implemented' % (cls, i, s.get('impl_method') or 'unnamed'))
                else:
                    errors.append('%s slot %d: pure slot resolves to %s' % (cls, i, got))
            elif own and strict:
                counts['nvga'] += 1
                report.append('%s slot %d: NVGA overrides %s' % (cls, i, want))
            else:
                errors.append('%s slot %d: %s, the family has %s' % (cls, i, got, want))
        report.append('%-28s <- %-28s %3d slots: %s' % (cls, base, len(vt),
                      ', '.join('%s %d' % kv for kv in counts.items() if kv[1])))
    for u in sorted(obj.undefined() & private):
        errors.append('undefined reference to the non-exported family symbol %s' % u)
    return errors, report


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('table')
    ap.add_argument('header')
    ap.add_argument('--sdk')
    ap.add_argument('--cflags', default='')
    ap.add_argument('--cxx', default='clang++')
    ap.add_argument('--obj')
    ap.add_argument('--class', dest='classes', action='append', default=[])
    ap.add_argument('--keep', help='directory to leave the probe source and object in')
    a = ap.parse_args()
    table = json.load(open(a.table))
    if a.obj:
        pairs = [tuple(c.split('=', 1)) for c in a.classes]
        errors, report = check(MachO(a.obj), pairs, table, strict=True)
    else:
        bases = [b for b, c in table['classes'].items() if c['kind'] == 'base']
        work = a.keep or tempfile.mkdtemp(prefix='nvga-probe-')
        os.makedirs(work, exist_ok=True)
        src, obj = os.path.join(work, 'probe.cpp'), os.path.join(work, 'probe.o')
        with open(src, 'w') as f:
            f.write('#include "%s"\n' % os.path.abspath(a.header))
            for b in bases:
                f.write('class NVGAProbe_%s : public %s {\npublic:\n    ~NVGAProbe_%s() override;\n'
                        '    NVGA_IOFAM_FORWARD_%s\n};\nNVGAProbe_%s::~NVGAProbe_%s() {}\n' % (b, b, b, b, b, b))
        flags = sdk_flags(a.sdk) if a.sdk else HOST_FLAGS
        r = subprocess.run(a.cxx.split() + flags + a.cflags.split() + ['-c', src, '-o', obj], capture_output=True, text=True)
        if r.returncode:
            sys.stderr.write(r.stderr)
            raise SystemExit('probe does not compile (%s mode)' % ('SDK' if a.sdk else 'host'))
        errors, report = check(MachO(obj), [('NVGAProbe_%s' % b, b) for b in bases], table, strict=False)
    for l in report:
        print(l)
    for e in errors:
        print('ERROR', e)
    print('%s: %d errors' % ('FAIL' if errors else 'PASS', len(errors)))
    sys.exit(1 if errors else 0)


if __name__ == '__main__':
    main()
