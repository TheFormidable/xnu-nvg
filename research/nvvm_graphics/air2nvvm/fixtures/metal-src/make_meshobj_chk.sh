#!/bin/sh
# meshobj_chk.ll (pb37): Apple's AIR of meshobj.metal (meshobj.air, disassembled by LLVM 20) with two hand edits that
# make pb35's task pipeline check what the unmodified pair cannot (its payload word is 0, which uninitialized memory
# could also read):
#   objectChk       objectMain with thread 1, not thread 0, writing the payload and setting the mesh grid
#   meshPayloadChk  meshPayload moving the triangle by base + other - 7: 0 only when both payload words arrive
# Metal source of the same (to rebuild with Apple's compiler on the Mac): meshobj.metal's objectMain with `ti == 1`, and
# meshPayload with `float(pl.base + pl.other - 7u)`.
# usage: make_meshobj_chk.sh   (cloud: llvm-dis-20)
set -eu
cd "$(dirname "$0")"
llvm-dis-20 meshobj.air -o - | sed \
  -e 's/@objectMain\b/@objectChk/g; s/@meshPayload\b/@meshPayloadChk/g' \
  -e '/^define void @objectChk/,/^}/ s/%5 = icmp eq i32 %3, 0/%5 = icmp eq i32 %3, 1/' \
  -e '/^define void @meshPayloadChk/,/^}/ s/^  %10 = load i32, ptr addrspace(6) %9, align 4, !tbaa !53$/  %base = load i32, ptr addrspace(6) %9, align 4, !tbaa !53\
  %po = getelementptr inbounds %struct.Payload, ptr addrspace(6) %1, i64 0, i32 1\
  %other = load i32, ptr addrspace(6) %po, align 4, !tbaa !58\
  %sum = add i32 %base, %other\
  %10 = sub i32 %sum, 7/' > meshobj_chk.ll
grep -q 'icmp eq i32 %3, 1' meshobj_chk.ll && grep -q '%10 = sub i32 %sum, 7' meshobj_chk.ll
