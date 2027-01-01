#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""iofam_fields_asm.py BINARY TABLE.json [--write] [--objdump PATH]

NVGA-A7/A8 (2508c38b:docs/historico/diseno/NVGA-A7-cabeceras-kdk.md §12, 2508c38b:docs/historico/diseno/NVGA-A8-sala-limpia.md §11 H7): the few data members of
IOAcceleratorFamily2 that NVGA's late framebuffer registration needs, recovered from the family's own machine code in a
Kernel Debug Kit. The KDK ships no dSYM for IOAcceleratorFamily2, so its classes have sizes and vtables but no fields;
these are read from how the family's (unstripped, symbol-named) methods use `this`:

  IOAccelDisplayMachine.framebuffer_count   uint32_t             what getFramebufferCount() returns
  IOAccelDisplayMachine.display_pipes       IOAccelDisplayPipe *[N]  the machine's pipe table, by framebuffer index
  IOAccelDisplayPipe.framebuffer            IOFramebuffer *      the framebuffer a pipe drives

The names are NVGA's (there is no DWARF to name them). BINARY is the KDK's IOAcceleratorFamily2 (x86_64, not stripped);
TABLE.json is the build's KDK table (kdk_contract.py), whose recorded SHA-256 of the binary must match, and whose
vtables and sizes name the virtual calls and bound the fields. The code is disassembled with llvm-objdump (Intel
syntax); nothing from the KDK is executed.

Each field must be backed by at least two independent functions that use it the same way, and must lie inside its
class's size (sizes_all); the pipe table's length comes from the layout (the next field the machine's methods touch,
and the IOAccelLegacyDisplayMachine table that mirrors it entry for entry up to that class's size), both must agree,
and nothing else of the machine may fall inside it. Any rule that does not hold stops the tool: nothing is guessed.

Without --write it prints the evidence and, when the table already has a 'family_fields' section, checks that the
section is what the binary gives (exit 1 otherwise). With --write it adds or replaces that section: one new top-level
key, every other byte of the table unchanged.
"""
import argparse, hashlib, json, os, re, shutil, subprocess, sys

FAMILY_REL = 'System/Library/Extensions/IOAcceleratorFamily2.kext/Contents/MacOS/IOAcceleratorFamily2'
DM, LDM, PIPE, ACCEL = 'IOAccelDisplayMachine', 'IOAccelLegacyDisplayMachine', 'IOAccelDisplayPipe', \
    'IOGraphicsAccelerator2'

# the methods read, by mangled name (C++ Itanium ABI of the KDK's symbols)
SYM = {
    'getFramebufferCount': '__ZNK21IOAccelDisplayMachine19getFramebufferCountEv',
    'dm_init': '__ZN21IOAccelDisplayMachine4initEP22IOGraphicsAccelerator2',
    'found_framebuffer': '__ZN21IOAccelDisplayMachine17found_framebufferEP13IOFramebuffer',
    'legacy_found_framebuffer': '__ZN27IOAccelLegacyDisplayMachine17found_framebufferEP13IOFramebuffer',
    'pipe_getFramebuffer': '__ZNK18IOAccelDisplayPipe14getFramebufferEv',
    'pipe_init': '__ZN18IOAccelDisplayPipe4initEP22IOGraphicsAccelerator2P21IOAccelDisplayMachineP13IOFramebufferj',
}
# methods of the machine that walk its pipes (each one that does is evidence; at least two must)
WALKERS = [
    '__ZN21IOAccelDisplayMachine24display_mode_will_changeEj',
    '__ZN21IOAccelDisplayMachine23display_mode_did_changeEj',
    '__ZN21IOAccelDisplayMachine26framebuffer_will_power_offEj',
    '__ZN21IOAccelDisplayMachine24framebuffer_did_power_onEj',
    '__ZN21IOAccelDisplayMachine22framebuffer_terminatedEj',
    '__ZNK21IOAccelDisplayMachine16getIOFramebufferEj',
    '__ZNK21IOAccelDisplayMachine19isFramebufferActiveEj',
    '__ZN21IOAccelDisplayMachine17found_framebufferEP13IOFramebuffer',
    '__ZN27IOAccelLegacyDisplayMachine17found_framebufferEP13IOFramebuffer',
    '__ZN27IOAccelLegacyDisplayMachine24display_mode_will_changeEj',
    '__ZN27IOAccelLegacyDisplayMachine23display_mode_did_changeEj',
]
ARGS = ['rdi', 'rsi', 'rdx', 'rcx', 'r8', 'r9']           # SysV: this, then the arguments
CALLER_SAVED = ['rax', 'rcx', 'rdx', 'rsi', 'rdi', 'r8', 'r9', 'r10', 'r11']
SIZE = {'byte': 1, 'word': 2, 'dword': 4, 'qword': 8}

_R64 = {}
for _b in 'abcd':
    for _n in ('r%sx', 'e%sx', '%sx', '%sl', '%sh'):
        _R64[_n % _b] = 'r%sx' % _b
for _b in ('si', 'di', 'bp', 'sp'):
    for _n in ('r' + _b, 'e' + _b, _b, _b + 'l'):
        _R64[_n] = 'r' + _b
for _k in range(8, 16):
    for _s in ('', 'd', 'w', 'b'):
        _R64['r%d%s' % (_k, _s)] = 'r%d' % _k


def r64(r):
    return _R64.get(r)


class Fail(Exception):
    pass


def need(cond, msg):
    if not cond:
        raise Fail(msg)


# ---- disassembly ----

INSN_RE = re.compile(r'^\s+([0-9a-f]+):\s+(\S+)(?:\s+(.*?))?\s*$')
FUNC_RE = re.compile(r'^([0-9a-f]+) <(.+)>:$')
MEM_RE = re.compile(r'^(?:(byte|word|dword|qword|xmmword|ymmword|tbyte) ptr )?\[([^\]]+)\]$')


class Insn:
    __slots__ = ('addr', 'op', 'args', 'target', 'text')

    def __init__(self, addr, op, rest):
        self.addr = addr
        self.op = op
        rest = rest or ''
        self.target = None
        m = re.search(r'<([^>+]+)(\+0x[0-9a-f]+)?>\s*$', rest)
        if m and op.startswith(('call', 'jmp')) and not m.group(2):
            self.target = m.group(1)
        rest = rest.split('##')[0].strip()
        rest = re.sub(r'\s*<[^>]*>\s*$', '', rest)
        self.text = ('%s\t%s' % (op, rest)).strip()
        self.args = split_args(rest)


def split_args(s):
    out, depth, cur = [], 0, ''
    for ch in s:
        if ch == '[':
            depth += 1
        elif ch == ']':
            depth -= 1
        if ch == ',' and depth == 0:
            out.append(cur.strip())
            cur = ''
        else:
            cur += ch
    if cur.strip():
        out.append(cur.strip())
    return out


def mem(arg):
    """'qword ptr [rbx + 8*r14 + 0x88]' -> (size or None, base, index, scale, disp); None if not memory."""
    m = MEM_RE.match(arg)
    if not m:
        return None
    size = SIZE.get(m.group(1)) if m.group(1) else None
    base = index = None
    scale, disp = 1, 0
    for sign, term in re.findall(r'([+-]?)\s*([^+\-\s]+)', m.group(2)):
        neg = sign == '-'
        if re.match(r'^(0x[0-9a-f]+|\d+)$', term):
            disp += -int(term, 0) if neg else int(term, 0)
        elif '*' in term:
            sc, ix = term.split('*')
            scale, index = int(sc), r64(ix)
        else:
            if base is None:
                base = r64(term) or term
            else:
                index = r64(term)
    return size, base, index, scale, disp


def objdump_path(given):
    for p in ([given] if given else []) + ['llvm-objdump', 'llvm-objdump-18', 'llvm-objdump-19', 'llvm-objdump-17']:
        if p and shutil.which(p):
            return shutil.which(p)
    raise SystemExit('llvm-objdump not found (apt install llvm)')


def disassemble(binary, objdump):
    out = subprocess.run([objdump, '-d', '--no-show-raw-insn', '--x86-asm-syntax=intel', binary],
                         check=True, stdout=subprocess.PIPE, universal_newlines=True).stdout
    funcs, cur = {}, None
    for line in out.splitlines():
        m = FUNC_RE.match(line)
        if m:
            cur = funcs.setdefault(m.group(2), [])
            continue
        m = INSN_RE.match(line)
        if m and cur is not None:
            cur.append(Insn(int(m.group(1), 16), m.group(2), m.group(3)))
    return funcs


# ---- what a method does with `this` ----

class Access:
    __slots__ = ('insn', 'kind', 'size', 'index', 'scale', 'disp', 'reg')

    def __init__(self, insn, kind, size, index, scale, disp, reg):
        self.insn, self.kind, self.size, self.index, self.scale, self.disp, self.reg = \
            insn, kind, size, index, scale, disp, reg


def analyse(insns):
    """Linear scan of one method. Register values: ('arg', k) (k = 0 is `this`), ('elem', disp, index register) for a
    word loaded from this's table at disp, ('field', disp, size) for a word loaded from [this+disp], ('vptr', value)
    for the first word of a value, ('ret', callee, call) after a call. Returns the accesses to `this`, the calls and the compares,
    each with the register values it saw. A linear scan is conservative for what it proves here: a value is only
    known along straight-line code, and every rule below also checks the instruction it relies on."""
    reg = {r: ('arg', k) for k, r in enumerate(ARGS)}
    acc, calls, cmps, idx_loads = [], [], [], []

    def val(r):
        return reg.get(r64(r) or r)

    for ins in insns:
        a = ins.args
        ops = [mem(x) for x in a]
        # accesses to this
        for k, mo in enumerate(ops):
            if not mo:
                continue
            size, base, index, scale, disp = mo
            if base and reg.get(base) == ('arg', 0):
                if ins.op == 'lea':
                    kind = 'lea'
                elif ins.op in ('mov', 'movzx', 'movsx', 'movsxd') and k == 0:
                    kind = 'store'
                elif ins.op in ('mov', 'movzx', 'movsx', 'movsxd'):
                    kind = 'load'
                elif ins.op in ('cmp', 'test'):
                    kind = 'compare'
                elif ins.op in ('inc', 'dec', 'add', 'sub', 'and', 'or', 'xor') and k == 0:
                    kind = 'update'
                else:
                    kind = ins.op
                other = a[1 - k] if len(a) == 2 else None
                acc.append(Access(ins, kind, size, index, scale, disp, other))
        # register effects
        if ins.op.startswith('call'):
            if ops and ops[0]:
                size, base, index, scale, disp = ops[0]
                v = reg.get(base)
                callee = ('virtual', v[1] if v and v[0] == 'vptr' else None, disp)
            else:
                callee = ('direct', ins.target)
            calls.append((ins, callee, reg.get('rdi'), reg.get('rsi')))
            for r in CALLER_SAVED:
                reg.pop(r, None)
            reg['rax'] = ('ret', callee, ins)
            continue
        if ins.op in ('cmp',) and len(a) == 2:
            cmps.append((ins, [('mem', ops[k], reg.get(ops[k][1])) if ops[k] else val(x) for k, x in enumerate(a)]))
        if not a:
            continue
        dst = r64(a[0]) if not ops[0] else None
        if dst is None:
            continue
        if ins.op in ('mov', 'movzx', 'movsxd') and len(a) == 2:
            src = ops[1]
            if src:
                size, base, index, scale, disp = src
                bv = reg.get(base)
                if bv == ('arg', 0) and index:
                    v = ('elem', disp, index)
                    idx_loads.append((ins, disp, index))
                elif bv == ('arg', 0):
                    v = ('field', disp, size)
                elif bv is not None and disp == 0 and not index:
                    v = ('vptr', bv)
                else:
                    v = None
                reg[dst] = v
            elif r64(a[1]):
                reg[dst] = reg.get(r64(a[1]))
            else:
                reg[dst] = None
        elif ins.op in ('xor', 'sub') and len(a) == 2 and r64(a[1]) == dst:
            reg[dst] = None
        elif ins.op in ('cmp', 'test', 'push', 'bt'):
            pass
        else:
            reg[dst] = None
    return acc, calls, cmps, idx_loads


def slot_name(table, cls, disp):
    """The name the class's vtable gives a virtual call `call [vptr + disp]` (address point = vtable + 16)."""
    slots = table['classes'].get(cls, {}).get('slots') or table['roots'].get(cls, {}).get('slots') or []
    i = disp // 8
    return slots[i].get('name') if disp % 8 == 0 and 0 <= i < len(slots) else None


def hx(v):
    return '%#x' % v


def ev(fn, ins, use):
    return {'function': fn, 'address': hx(ins.addr), 'insn': ins.text, 'use': use}


def run(binary, table, objdump):
    funcs = disassemble(binary, objdump)
    size = {c: int(table['sizes_all'][c], 16) for c in (DM, LDM, PIPE, ACCEL)}

    def get(name):
        need(name in funcs, 'no function %s in the binary' % name)
        return funcs[name]

    A = {}

    def an(name):
        if name not in A:
            A[name] = analyse(get(name))
        return A[name]

    # -- the accelerator a machine belongs to: IOAccelDisplayMachine::init(IOGraphicsAccelerator2 *) stores it --
    acc, _, _, _ = an(SYM['dm_init'])
    st = [x for x in acc if x.kind == 'store' and x.size in (None, 8) and r64(x.reg or '') == 'rsi' and not x.index]
    need(len(st) == 1, 'IOAccelDisplayMachine::init: no single store of its IOGraphicsAccelerator2 argument')
    accel_off = st[0].disp
    accel_ev = ev(SYM['dm_init'], st[0].insn, 'stores the IOGraphicsAccelerator2 * argument: the machine\'s '
                  'accelerator at %s' % hx(accel_off))

    count_ev, pipes_ev = [], []
    counts, pipes = set(), set()

    # -- getFramebufferCount: a leaf that returns one dword of this --
    acc, calls, _, _ = an(SYM['getFramebufferCount'])
    body = [i for i in get(SYM['getFramebufferCount']) if i.op not in ('push', 'pop', 'nop') and
            i.text != 'mov\trbp, rsp']
    need(len(acc) == 1 and acc[0].kind == 'load' and acc[0].size == 4 and not acc[0].index and r64(acc[0].reg) == 'rax'
         and not calls and [i.op for i in body] == ['mov', 'ret'],
         'getFramebufferCount is not `mov eax, dword ptr [this + X]; ret`')
    counts.add(acc[0].disp)
    count_ev.append(ev(SYM['getFramebufferCount'], acc[0].insn, 'returns it (uint32)'))

    # -- found_framebuffer: the new pipe (createDisplayPipe of the accelerator) is stored at table[count], count++ --
    fn = SYM['found_framebuffer']
    acc, calls, cmps, idx = an(fn)
    cdp = [c for c in calls if c[1][0] == 'virtual' and c[1][1] == ('field', accel_off, 8) and
           (slot_name(table, ACCEL, c[1][2]) or '').startswith('__ZN22IOGraphicsAccelerator217createDisplayPipe')]
    need(len(cdp) == 1, 'found_framebuffer: no single call of the accelerator\'s createDisplayPipe slot')
    cdp_ins = cdp[0][0]
    stores = [x for x in acc if x.kind == 'store' and x.size in (None, 8) and x.index and x.scale == 8 and
              x.insn.addr > cdp_ins.addr and r64(x.reg or '') == 'rax']
    need(len(stores) == 1, 'found_framebuffer: no single indexed store of createDisplayPipe\'s result into this')
    s = stores[0]
    pipes.add(s.disp)
    # the index register holds the count, loaded just before the store
    ld = [x for x in acc if x.kind == 'load' and x.size == 4 and not x.index and
          cdp_ins.addr < x.insn.addr < s.insn.addr and r64(x.reg) == s.index]
    need(len(ld) == 1, 'found_framebuffer: the store\'s index is not a dword of this loaded after createDisplayPipe')
    incs = [x for x in acc if x.kind == 'update' and x.insn.op == 'inc' and x.size == 4 and not x.index and
            x.insn.addr > s.insn.addr]
    need(len(incs) == 1 and incs[0].disp == ld[0].disp, 'found_framebuffer: the indexing dword is not incremented')
    counts.add(ld[0].disp)
    pipes_ev.append(ev(fn, cdp_ins, 'IOGraphicsAccelerator2 slot %d (%s) of the accelerator ([this + %s])' % (
        cdp[0][1][2] // 8, 'createDisplayPipe', hx(accel_off))))
    pipes_ev.append(ev(fn, s.insn, 'stores the new pipe at table[count]'))
    count_ev.append(ev(fn, ld[0].insn, 'index of the new pipe'))
    count_ev.append(ev(fn, incs[0].insn, 'incremented after the pipe is stored'))
    # the same method first looks for the framebuffer among the pipes: getFramebuffer(table[i]) == fb
    look = [c for c in calls if c[1] == ('direct', SYM['pipe_getFramebuffer']) and c[2] and c[2][0] == 'elem']
    need(len(look) == 1, 'found_framebuffer: no lookup through IOAccelDisplayPipe::getFramebuffer(table[i])')
    pipes.add(look[0][2][1])
    pipes_ev.append(ev(fn, [i for i in idx if i[1] == look[0][2][1]][0][0],
                       'table[i], passed to IOAccelDisplayPipe::getFramebuffer'))
    fb_cmp = [c for c in cmps if ('arg', 1) in c[1] and any(v and v[0] == 'ret' and v[1] ==
                                                         ('direct', SYM['pipe_getFramebuffer']) for v in c[1])]
    need(len(fb_cmp) == 1,
         'found_framebuffer: getFramebuffer(table[i]) is not compared with the IOFramebuffer argument')
    pipe_fb_cmp_ev = ev(fn, fb_cmp[0][0], 'compares IOAccelDisplayPipe::getFramebuffer(table[i]) with its '
                        'IOFramebuffer * argument')

    # -- walkers: table[i] for i < count, used as an IOAccelDisplayPipe --
    walkers_seen = []
    legacy_tables = {}
    for fn in WALKERS:
        if fn not in funcs:
            continue
        acc, calls, cmps, idx = an(fn)
        uses = []
        for c in calls:
            ins, callee, rdi, rsi = c
            v = rdi
            if callee[0] == 'virtual' and callee[1] and callee[1][0] == 'elem':
                nm = slot_name(table, PIPE, callee[2])
                if nm:
                    uses.append((callee[1][1], ins, 'table[i]->%s (IOAccelDisplayPipe slot %d)' % (
                        nm, callee[2] // 8)))
            elif callee[0] == 'direct' and v and v[0] == 'elem' and \
                    (callee[1] or '').startswith('__ZNK18IOAccelDisplayPipe'):
                uses.append((v[1], ins, 'table[i] passed to %s' % callee[1]))
        # loop bounds: cmp index, reg-holding-a-dword-of-this (or the reverse)
        bounds = []
        for k, ins in enumerate(get(fn)):
            if ins.op != 'cmp' or len(ins.args) != 2 or mem(ins.args[0]) or mem(ins.args[1]):
                continue
            regs = [r64(x) for x in ins.args]
            for ix_ins, disp, ixr in idx:
                if ixr not in regs or ix_ins.addr > ins.addr:
                    continue
                other = regs[1 - regs.index(ixr)]
                lds = [x for x in acc if x.kind == 'load' and x.size == 4 and not x.index and r64(x.reg) == other
                       and x.insn.addr < ins.addr]
                if lds:
                    bounds.append((disp, lds[-1], ins))
        if fn.startswith(('__ZN21', '__ZNK21')):   # IOAccelDisplayMachine's own: its table
            for d, ins, use in uses:
                pipes.add(d)
            for d, ins, use in uses[:1]:
                pipes_ev.append(ev(fn, ins, use))
            for d, ld, ins in bounds[:1]:
                counts.add(ld.disp)
                count_ev.append(ev(fn, ld.insn, 'bound of the walk over table %s (%s)' % (hx(d), ins.text)))
            if uses or bounds:
                walkers_seen.append(fn)
        else:
            # IOAccelLegacyDisplayMachine: its own table, filled from the base table entry for entry
            for x in acc:
                if x.kind == 'store' and x.index and x.scale == 8:
                    src = [i for i in idx if i[2] == x.index and i[1] != x.disp]
                    if src:
                        legacy_tables.setdefault(x.disp, []).append((fn, x, src[0]))
            for d, ld, ins in bounds[:1]:
                counts.add(ld.disp)
                count_ev.append(ev(fn, ld.insn, 'bound of the walk over table %s (%s)' % (hx(d), ins.text)))

    need(len(counts) == 1, 'the framebuffer count is not one offset: %s' % sorted(hx(c) for c in counts))
    need(len(pipes) == 1, 'the pipe table is not one offset: %s' % sorted(hx(p) for p in pipes))
    count_off, pipes_off = counts.pop(), pipes.pop()
    need(len({e['function'] for e in count_ev}) >= 2, 'the count has fewer than two functions behind it')
    need(len({e['function'] for e in pipes_ev}) >= 2, 'the pipe table has fewer than two functions behind it')

    # -- the pipe table's length --
    # (a) the next field of the machine after the table: every access to `this` in every method of the machine and of
    #     IOAccelLegacyDisplayMachine, other than the table's own indexed ones
    touched = {}
    for name in funcs:
        if not re.match(r'__ZNK?(21IOAccelDisplayMachine|27IOAccelLegacyDisplayMachine)\d', name) or \
                re.match(r'__ZNK?\d+\w+?9MetaClass', name) or '.cold.' in name:
            continue
        acc = an(name)[0]
        for x in acc:
            if x.index and x.disp in (pipes_off,) + tuple(legacy_tables):
                continue
            touched.setdefault(x.disp, []).append((name, x))
    after = sorted(d for d in touched if d > pipes_off)
    need(after and after[0] == count_off,
         'the first field after the table (%s) is not the count (%s)' % (
             hx(after[0]) if after else None, hx(count_off)))
    inside = sorted(d for d in touched if pipes_off <= d < count_off)
    need(not inside, 'fields of the machine inside the pipe table: %s' % [hx(d) for d in inside])
    inside = sorted(d for d in touched if count_off < d < count_off + 4)
    need(not inside, 'fields of the machine inside the count: %s' % [hx(d) for d in inside])
    need((count_off - pipes_off) % 8 == 0, 'the table does not end on a pointer boundary')
    n_layout = (count_off - pipes_off) // 8
    # (b) IOAccelLegacyDisplayMachine's mirror table: right after IOAccelDisplayMachine, up to its own end
    need(len(legacy_tables) == 1, 'IOAccelLegacyDisplayMachine: no single table filled from the base table')
    lt_off, lt_uses = list(legacy_tables.items())[0]
    need(all(u[2][1] == pipes_off for u in lt_uses), 'the legacy table is not filled from the pipe table')
    need(lt_off == size[DM], 'the legacy table does not start at sizeof(IOAccelDisplayMachine)')
    lt_inside = sorted(d for d in touched if lt_off <= d < size[LDM])
    need(not lt_inside, 'fields of IOAccelLegacyDisplayMachine inside its table: %s' % [hx(d) for d in lt_inside])
    need((size[LDM] - lt_off) % 8 == 0, 'the legacy table does not end on a pointer boundary')
    n_legacy = (size[LDM] - lt_off) // 8
    need(n_layout == n_legacy, 'the two lengths of the pipe table disagree: %d (layout) and %d (legacy mirror)' % (
        n_layout, n_legacy))
    fn, x, src = lt_uses[0]
    scanned = sorted({nm for d in touched for nm, _ in touched[d]})
    first_count = min((a for a in touched[count_off]), key=lambda t: t[1].insn.addr)
    n_ev = [
        ev(first_count[0], first_count[1].insn,
           'the first field of the machine after the table: across the %d methods of %s and %s, no access to this '
           'falls in [%s, %s) other than the table\'s own indexed ones, so the table holds (%s - %s) / 8 = %d pointers'
           % (len(scanned), DM, LDM, hx(pipes_off), hx(count_off), hx(count_off), hx(pipes_off), n_layout)),
        ev(fn, src[0], 'table[i] read for the IOAccelLegacyDisplayPipe mirror'),
        ev(fn, x.insn, 'mirror table[i] at sizeof(%s) = %s, with no other access to this up to sizeof(%s) = %s: '
           '(%s - %s) / 8 = %d pointers' % (DM, hx(size[DM]), LDM, hx(size[LDM]), hx(size[LDM]), hx(lt_off),
                                            n_legacy)),
    ]
    # what found_framebuffer checks before it creates a pipe (reported, not a length: it is a value of the accelerator)
    acc, calls, cmps, idx = an(SYM['found_framebuffer'])
    limit = [c for c in cmps if any(v and v[0] == 'mem' and v[2] == ('field', accel_off, 8) for v in c[1]) and
             c[0].addr < cdp_ins.addr]
    limit_note = None
    if len(limit) == 1:
        mo = [v[1] for v in limit[0][1] if v and v[0] == 'mem'][0]
        limit_note = ev(SYM['found_framebuffer'], limit[0][0],
                        'refuses a new pipe when count >= this dword of the accelerator (%s + %s); not a length: '
                        'IOGraphicsAccelerator2::initializeConfigStructure sets it, the table is bounded by layout'
                        % (hx(accel_off), hx(mo[4])))

    # -- the pipe's framebuffer --
    fb_offs, fb_ev = set(), []
    acc, calls, _, _ = an(SYM['pipe_getFramebuffer'])
    body = [i for i in get(SYM['pipe_getFramebuffer']) if i.op not in ('push', 'pop', 'nop') and
            i.text != 'mov\trbp, rsp']
    need(len(acc) == 1 and acc[0].kind == 'load' and acc[0].size == 8 and not acc[0].index and r64(acc[0].reg) == 'rax'
         and not calls and [i.op for i in body] == ['mov', 'ret'],
         'IOAccelDisplayPipe::getFramebuffer is not `mov rax, qword ptr [this + F]; ret`')
    fb_offs.add(acc[0].disp)
    fb_ev.append(ev(SYM['pipe_getFramebuffer'], acc[0].insn, 'returns it'))
    fb_ev.append(pipe_fb_cmp_ev)
    acc, _, _, _ = an(SYM['pipe_init'])
    into_this = {x.insn.addr for x in acc if x.kind == 'store' and not x.index}
    # the IOFramebuffer * argument is the fourth register (rcx): follow its copies, in registers and (26C60) in a slot of
    # the function's own frame
    st = []
    fb_regs, fb_slots = {'rcx'}, set()
    own = lambda m: bool(m) and re.match(r'(?:qword ptr )?\[rbp - 0x[0-9a-f]+\]$', m)
    for ins in get(SYM['pipe_init']):
        a = ins.args
        if ins.op.startswith('call'):
            fb_regs -= set(CALLER_SAVED)
        elif ins.op == 'mov' and len(a) == 2 and r64(a[0]) and r64(a[1]):
            (fb_regs.add if r64(a[1]) in fb_regs else fb_regs.discard)(r64(a[0]))
        elif ins.op == 'mov' and len(a) == 2 and own(a[0]):
            (fb_slots.add if r64(a[1]) in fb_regs else fb_slots.discard)(a[0])
        elif ins.op == 'mov' and len(a) == 2 and r64(a[0]) and a[1] in fb_slots:
            fb_regs.add(r64(a[0]))
        elif ins.op == 'mov' and len(a) == 2 and mem(a[0]) and r64(a[1]) in fb_regs and ins.addr in into_this:
            st.append((ins, mem(a[0])))
        elif a and r64(a[0]) and ins.op not in ('cmp', 'test', 'push'):
            fb_regs.discard(r64(a[0]))
    need(len(st) == 1, 'IOAccelDisplayPipe::init: no single store of its IOFramebuffer * argument into this')
    fb_offs.add(st[0][1][4])
    fb_ev.append(ev(SYM['pipe_init'], st[0][0], 'stores the IOFramebuffer * argument'))
    need(len(fb_offs) == 1, 'the pipe\'s framebuffer is not one offset: %s' % sorted(hx(f) for f in fb_offs))
    fb_off = fb_offs.pop()
    ptouched = set()
    for name in funcs:
        if re.match(r'__ZNK?(18IOAccelDisplayPipe|24IOAccelLegacyDisplayPipe)\d', name) and '.cold.' not in name and \
                not re.match(r'__ZNK?\d+\w+?9MetaClass', name):
            ptouched |= {x.disp for x in an(name)[0]}
    inside = sorted(d for d in ptouched if fb_off < d < fb_off + 8)
    need(not inside, 'fields of the pipe inside its framebuffer pointer: %s' % [hx(d) for d in inside])

    # -- bounds against the classes' sizes --
    need(count_off + 4 <= size[DM], 'the count is outside IOAccelDisplayMachine')
    need(pipes_off >= int(table['sizes_all'].get('IOService', '0x88'), 16), 'the pipe table overlaps IOService')
    need(pipes_off + 8 * n_layout <= size[DM], 'the pipe table is outside IOAccelDisplayMachine')
    need(fb_off + 8 <= size[PIPE] and fb_off >= int(table['sizes_all'].get('IOService', '0x88'), 16),
         'the pipe\'s framebuffer is outside IOAccelDisplayPipe\'s own part')

    def dedup(evs):
        seen, out = set(), []
        for e in evs:
            k = (e['function'], e['address'])
            if k not in seen:
                seen.add(k)
                out.append(e)
        return out

    fields = [
        {'class': DM, 'name': 'framebuffer_count', 'offset': hx(count_off), 'size': 4, 'type': 'uint32_t',
         'evidence': dedup(count_ev)},
        {'class': DM, 'name': 'display_pipes', 'offset': hx(pipes_off), 'size': 8 * n_layout,
         'type': 'IOAccelDisplayPipe *', 'count': n_layout, 'evidence': dedup(pipes_ev), 'count_evidence': n_ev},
        {'class': PIPE, 'name': 'framebuffer', 'offset': hx(fb_off), 'size': 8, 'type': 'IOFramebuffer *',
         'evidence': dedup(fb_ev)},
    ]
    notes = [accel_ev] + ([limit_note] if limit_note else [])
    return fields, notes, walkers_seen


def sha256(path):
    h = hashlib.sha256()
    with open(path, 'rb') as f:
        for chunk in iter(lambda: f.read(1 << 20), b''):
            h.update(chunk)
    return h.hexdigest()


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('binary')
    ap.add_argument('table')
    ap.add_argument('--write', action='store_true')
    ap.add_argument('--objdump')
    a = ap.parse_args()
    raw = open(a.table).read()
    table = json.loads(raw)
    need_sum = table.get('binaries', {}).get(FAMILY_REL)
    got = sha256(a.binary)
    if need_sum and need_sum != got:
        raise SystemExit('%s: sha256 %s, the table records %s for %s' % (a.binary, got, need_sum, FAMILY_REL))
    try:
        fields, notes, walkers = run(a.binary, table, objdump_path(a.objdump))
    except Fail as e:
        raise SystemExit('FAIL (%s): %s. Nothing written: the field stays unknown.' % (table.get('build'), e))
    section = {
        'tool': 'tools/iofam_fields_asm.py',
        'disassembler': 'llvm-objdump -d --x86-asm-syntax=intel',
        'binary': FAMILY_REL,
        'binary_sha256': got,
        'names': 'NVGA\'s own (IOAcceleratorFamily2 has no dSYM)',
        'fields': fields,
        'notes': notes,
    }
    print('%s (IOAcceleratorFamily2 %s, sha256 %s...)' % (table.get('build'), table.get('family_version'), got[:16]))
    for f in fields:
        print('  %s.%s at %s, %d bytes (%s%s)' % (f['class'], f['name'], f['offset'], f['size'], f['type'],
                                                 ' x %d' % f['count'] if 'count' in f else ''))
        for e in f['evidence'] + f.get('count_evidence', []):
            print('      %-8s %-40s %-46s %s' % (e['address'], e['function'][:40], e['insn'], e['use']))
    print('  walkers of the table: %d (%s)' % (len(walkers), ', '.join(w[5:60] for w in walkers)))
    for e in notes:
        print('  note: %s %s %s: %s' % (e['address'], e['function'], e['insn'], e['use']))
    if a.write:
        doc = json.loads(raw)
        doc['family_fields'] = section
        text = json.dumps(doc, indent=None, separators=(',', ':'))
        old = json.dumps(table, indent=None, separators=(',', ':'))
        if old != raw:
            raise SystemExit('%s is not in kdk_contract.py\'s compact form: not rewritten' % a.table)
        open(a.table, 'w').write(text)
        print('%s: family_fields written' % a.table)
    elif 'family_fields' in table:
        if table['family_fields'] != json.loads(json.dumps(section)):
            print('FAIL: the table\'s family_fields differ from what the binary gives (rerun with --write)')
            return 1
        print('the table\'s family_fields are current')
    return 0


if __name__ == '__main__':
    sys.exit(main())
