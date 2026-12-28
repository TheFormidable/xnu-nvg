#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# The shape of an Apple VideoToolbox decoder plug-in, measured (no code copied): the CMFactoryFunction's arguments
# (registers it reads before CMDerivedObjectCreate) and, from the vtable it hands CMDerivedObjectCreate, which slots of
# CMBaseClass and of the decoder class are filled. Uses otool, nm and dyld_info (x86_64 slice).
#   python3 -I decoder_shape.py BUNDLE_EXECUTABLE FACTORY_SYMBOL
import re, subprocess, sys

exe, fn = sys.argv[1], sys.argv[2]
run = lambda *a: subprocess.run(a, capture_output=True, text=True).stdout
dis = run("otool", "-arch", "x86_64", "-tV", "-p", "_" + fn, exe).splitlines()
args, vt = [], None
lea = re.compile(r"^([0-9a-f]+)\s+leaq\s+(-?0x[0-9a-f]+)\(%rip\), %rsi")
for i, l in enumerate(dis[2:400]):
    for r in ("%rdi", "%esi", "%edi", "%rsi", "%rdx", "%rcx"):
        if re.search(r"mov\w*\s+" + re.escape(r) + r",", l) and r not in args:
            args.append(r)
    m = lea.match(l)
    if m and vt is None:
        nxt = dis[2 + i + 1].split()[0]
        vt = int(nxt, 16) + int(m.group(2), 16)
    if "_CMDerivedObjectCreate" in l:
        break
fix = {}
for l in run("dyld_info", "-arch", "x86_64", "-fixups", exe).splitlines():
    p = l.split()
    if len(p) >= 5 and p[2].startswith("0x") and p[3] == "rebase":
        fix[int(p[2], 16)] = int(p[4], 16)
def slots(base, first, n):
    return ["fn" if base + first + 8 * k in fix else "-" for k in range(n)]
print("factory %s: argument registers read before CMDerivedObjectCreate: %s" % (fn, " ".join(args)))
if vt is None:
    print("vtable: not found"); sys.exit(0)
base_cls, dec_cls = fix.get(vt + 8), fix.get(vt + 16)
print("vtable at 0x%x: reserved %s, CMBaseClass* -> 0x%x, decoder class* -> 0x%x" %
      (vt, "0" if vt not in fix else "ptr", base_cls or 0, dec_cls or 0))
raw = run("otool", "-arch", "x86_64", "-s", "__DATA_CONST", "__const", exe)
mem = {}
for l in raw.splitlines():
    p = l.split()
    if p and re.fullmatch(r"[0-9a-f]{16}", p[0]):
        a = int(p[0], 16)
        for k, b in enumerate(p[1:]):
            mem[a + k] = int(b, 16)
u32 = lambda a: sum(mem.get(a + k, 0) << (8 * k) for k in range(4))
u64 = lambda a: sum(mem.get(a + k, 0) << (8 * k) for k in range(8))
if base_cls:
    # CoreMedia/CMBase.h (public, #pragma pack(4)): version, derivedStorageSize, then 7 function slots and protocolVTable
    print("CMBaseClass: version %u, derivedStorageSize %u, slots equal invalidate finalize copyDebugDescription "
          "copyProperty setProperty notificationBarrier protocolVTable: %s" %
          (u32(base_cls), u64(base_cls + 4), " ".join(slots(base_cls, 12, 8))))
if dec_cls:
    print("decoder class: version %u, the next 12 pointer slots: %s" % (u32(dec_cls), " ".join(slots(dec_cls, 4, 12))))
