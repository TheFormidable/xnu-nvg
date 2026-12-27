#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""check_fields_sdk.py TABLE.json --sdk SDK [--cxx clang++] [--target x86_64-apple-macos11]

NVGA-A7: does the SDK NVGA compiles against (MacOSX11.3.sdk Kernel.framework) lay the roots out as the running build
does? The build's layout is the DWARF of its KDK (kdk_contract.py, 'fields' of each root); the SDK's is what clang
computes from the SDK headers (-fdump-record-layouts, no code is generated). For every root: the size, and every data
member the class itself declares, matched by name.

  - same name, same offset: agrees;
  - same name, another offset, or another class size: ERROR (code compiled against the SDK would touch the wrong
    bytes), unless the name is reserved padding (__reserved*, __resv*, __opaque*), which is reported;
  - a member only one side declares: reported (the SDK keeps private members opaque, e.g. IOUserClient's __reserved).
Exit 1 on any ERROR.
"""
import argparse, json, os, re, subprocess, sys, tempfile

# Reserved padding: a name both sides use for room kept opaque, never a member code touches.
PADDING = re.compile(r'^__(reserved|resv|opaque)')
ORDER = ['OSMetaClassBase', 'OSObject', 'IORegistryEntry', 'IOService', 'IOUserClient']
FLAGS = ['-mkernel', '-DKERNEL', '-std=gnu++17', '-fno-rtti', '-fno-exceptions', '-fapple-kext', '-fsyntax-only',
         '-Xclang', '-fdump-record-layouts']


def sdk_layouts(cxx, target, sdk, classes):
    kh = os.path.join(sdk, 'System/Library/Frameworks/Kernel.framework/Headers')
    with tempfile.TemporaryDirectory() as d:
        src = os.path.join(d, 'layouts.cpp')
        with open(src, 'w') as f:
            f.write('#include <IOKit/IOService.h>\n#include <IOKit/IOUserClient.h>\n')
            f.write('unsigned long nvga_layouts[] = {%s};\n' % ', '.join('sizeof(%s)' % c for c in classes))
        r = subprocess.run(cxx.split() + ['-target', target, '-isystem', kh] + FLAGS + [src],
                           capture_output=True, text=True)
    if r.returncode:
        sys.stderr.write(r.stderr)
        raise SystemExit('the SDK headers do not compile')
    out = {}
    cur, lines = None, []
    for line in r.stdout.splitlines():
        m = re.match(r'\s*0 \| (?:class|struct) (\w+)$', line)
        if m and cur is None:
            cur, lines = m.group(1), []
            continue
        if cur is None:
            continue
        sz = re.search(r'\[sizeof=(\d+)', line)
        if sz:
            if cur in classes and cur not in out:
                out[cur] = {'size': int(sz.group(1)), 'fields': lines}
            cur = None
            continue
        # direct members only: exactly two spaces of nesting after the bar
        m = re.match(r'\s*(\d+)(?::(\d+)-(\d+))? \|   (\S.*)$', line)
        if m and not m.group(4).startswith(' ') and not m.group(4).startswith('('):
            decl = m.group(4)
            if decl.endswith('(primary base)') or decl.endswith('(base)'):
                continue
            name = decl.split()[-1]
            lines.append({'name': name, 'offset': int(m.group(1)), 'decl': decl,
                          'bit': (int(m.group(2)), int(m.group(3))) if m.group(2) else None})
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('table')
    ap.add_argument('--sdk', required=True)
    ap.add_argument('--cxx', default='clang++')
    ap.add_argument('--target', default='x86_64-apple-macos11')
    a = ap.parse_args()
    t = json.load(open(a.table))
    sdk = sdk_layouts(a.cxx, a.target, a.sdk, ORDER)
    errors = 0
    for r in ORDER:
        dw = t['roots'][r]
        if 'fields' not in dw:
            raise SystemExit('%s: %s has no DWARF fields' % (a.table, r))
        s = sdk.get(r)
        if s is None:
            print('%-16s not laid out by the SDK' % r); errors += 1; continue
        dsize = int(dw['dwarf_size'], 16)
        same, info = [], []
        if s['size'] != dsize:
            print('ERROR %s: size SDK %#x, macOS %s %#x' % (r, s['size'], t['build'], dsize)); errors += 1
        dfields = {f['name']: f for f in dw['fields'] if f['name'] != '<base>' and not f['name'].startswith('_vptr')}
        sfields = {f['name']: f for f in s['fields']}
        for n, f in dfields.items():
            g = sfields.get(n)
            if g is None:
                info.append('%s only in macOS (%s @%#x)' % (n, f.get('access', '?'), f['offset']))
            elif g['offset'] != f['offset'] and PADDING.match(n):
                info.append('%s padding: SDK %s @%#x, macOS %s @%#x' % (n, g['decl'], g['offset'], f['type'], f['offset']))
            elif g['offset'] != f['offset']:
                print('ERROR %s::%s: SDK @%#x, macOS %s @%#x' % (r, n, g['offset'], t['build'], f['offset'])); errors += 1
            else:
                same.append(n)
        for n, g in sfields.items():
            if n not in dfields:
                info.append('%s only in the SDK (%s @%#x)' % (n, g['decl'], g['offset']))
        print('%-16s size %#x: %d members agree%s' % (r, dsize, len(same), ' (%s)' % ', '.join(same) if same else ''))
        for i in info:
            print('    ' + i)
    print('%s: %d errors (SDK %s vs macOS %s)' % ('FAIL' if errors else 'PASS', errors, os.path.basename(a.sdk.rstrip('/')),
                                                 t['build']))
    sys.exit(1 if errors else 0)


if __name__ == '__main__':
    main()
