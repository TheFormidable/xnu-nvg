#!/usr/bin/env python3
"""K0e input: the exact C declaration the RM sees for each of the symbols it asks the OS for.

For every symbol in ogkm-620.70.06-rm-undefined-macho.txt this finds an RM translation unit that references it
(llvm-nm -u on the K0c objects), parses that unit with libclang using its own K0c compile flags, and records the
declaration in scope: kind, return type, parameters, variadic, and the header that declares it. Nothing is guessed:
a symbol whose declaration is not found is reported as such.

usage: gen_rm_prototypes.py <ogkm-tree> <k0c-out> <undefined.txt> <out.csv>
needs: pip install clang==18.1.8 (Python bindings) and libclang 18.
"""
import csv, os, re, shlex, subprocess, sys
from collections import defaultdict
import clang.cindex as ci

LIB = os.environ.get('LIBCLANG', '/usr/lib/llvm-18/lib/libclang-18.so.1')
# libclang does not find its own builtin headers (stddef.h...) unless told; an unknown type silently becomes int
RES = os.environ.get('CLANG_RESOURCE_DIR') or subprocess.run(['clang', '-print-resource-dir'], capture_output=True, text=True).stdout.strip()
ci.Config.set_library_file(LIB)

tree, out_dir, undef_path, out_csv = map(os.path.abspath, sys.argv[1:5])
rm = os.path.join(tree, 'src', 'nvidia')
wanted = [l.strip() for l in open(undef_path) if l.strip()]
wset = set(wanted)

# objects -> source and flags, built exactly like build_rm_macho.sh names them
DROP = re.compile(r' -mcmodel=kernel| -mindirect-branch=\S+| -mindirect-branch-register| -fcf-protection=\S+| -mno-3dnow')
units = {}
for line in open(os.path.join(out_dir, 'compile-lines.txt')):
    m = re.search(r' -c (\S+\.c) ', line)
    src = m.group(1)
    flags = DROP.sub('', re.sub(r' -c \S+\.c .*', '', line.rstrip('\n')).replace('__CC__ ', '', 1))
    obj = src.replace('../', 'common_', 1) if src.startswith('../') else src
    obj = obj.replace('/', '_')[:-2] + '.o'
    units[obj] = (src, flags)

# which object references which wanted symbol
refs = defaultdict(set)
for obj in sorted(units):
    p = os.path.join(out_dir, 'obj', obj)
    if not os.path.exists(p):
        continue
    for l in subprocess.run(['llvm-nm', '-u', p], capture_output=True, text=True).stdout.split('\n'):
        s = l.split()[-1].lstrip('_') if l.split() else ''
        if s in wset:
            refs[obj].add(s)

# greedy cover: fewest units that reference every symbol
left, chosen = set(wanted), []
while left:
    best = max(sorted(refs), key=lambda o: len(refs[o] & left), default=None)
    if best is None or not refs[best] & left:
        break
    chosen.append(best); left -= refs[best]
unreferenced = sorted(left)

def spell(t):
    return t.spelling

rows = {}
index = ci.Index.create()
os.chdir(rm)  # the compile lines use paths relative to src/nvidia
for obj in chosen:
    src, flags = units[obj]
    args = ['-target', 'x86_64-apple-macos13', '-resource-dir', RES, '-ffreestanding', '-fno-builtin', '-DNV_UNIX'] + shlex.split(flags)
    tu = index.parse(src, args=args, options=ci.TranslationUnit.PARSE_SKIP_FUNCTION_BODIES)
    errs = [d for d in tu.diagnostics if d.severity >= ci.Diagnostic.Error]
    if errs:
        sys.exit(f'K0E parse errors in {src}: ' + '; '.join(str(d) for d in errs[:5]))
    for c in tu.cursor.get_children():
        n = c.spelling
        if n not in wset or n in rows:
            continue
        if c.kind == ci.CursorKind.FUNCTION_DECL:
            ft = c.type
            params = [(spell(a.type), a.spelling) for a in c.get_arguments()]
            rows[n] = dict(symbol=n, unit=src, kind='function', ret=spell(c.result_type),
                           params=' | '.join(f'{t} {nm}'.strip() for t, nm in params) or 'void',
                           variadic=int(ft.kind == ci.TypeKind.FUNCTIONPROTO and ft.is_function_variadic()),
                           header=os.path.relpath(str(c.location.file), tree) if c.location.file else '')
        elif c.kind == ci.CursorKind.VAR_DECL:
            rows[n] = dict(symbol=n, unit=src, kind='variable', ret=spell(c.type), params='', variadic=0,
                           header=os.path.relpath(str(c.location.file), tree) if c.location.file else '')

with open(out_csv, 'w', newline='') as f:
    w = csv.DictWriter(f, fieldnames=['symbol', 'unit', 'kind', 'ret', 'params', 'variadic', 'header'], lineterminator='\n')
    w.writeheader()
    for s in wanted:
        w.writerow(rows.get(s, dict(symbol=s, unit='', kind='undeclared', ret='', params='', variadic=0, header='')))
missing = [s for s in wanted if s not in rows]
os.chdir(os.path.dirname(out_csv))
print(f'K0E prototypes {len(rows)} of {len(wanted)} units {len(chosen)} undeclared {len(missing)}')
for s in missing:
    print('  undeclared', s)
