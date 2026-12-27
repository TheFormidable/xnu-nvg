#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# U0 (K-UVM): the exact symbols NVIDIA's nvidia-uvm 620.70.06 asks of the kernel, from a real Linux build of it.
# Cloud only, no GPU: nothing is loaded, nothing is linked into a kext.
#
#   kernel/uvm/u0/build_uvm_linux.sh OGKM_TREE LINUX_HEADERS OUT_DIR [JOBS]
#
# OGKM_TREE      open-gpu-kernel-modules at tag 620.70.06, unmodified
# LINUX_HEADERS  a configured kernel tree (e.g. /usr/src/linux-headers-6.8.0-151-generic from linux-headers-generic)
#
# NVIDIA's own Kbuild runs with NV_KERNEL_MODULES="nvidia nvidia-uvm": nvidia-uvm's Kbuild relies on conftests that only
# nvidia.Kbuild requests (vm_fault_t, mmap_lock...), so building it alone gives a wrong conftest and does not compile.
# The nvidia module also wants the RM binary (nv-kernel.o_binary); it is irrelevant to nvidia-uvm's symbols, so when it
# is absent a one-symbol placeholder object stands in for it (written in the build tree, never shipped).
# Output:
#   uvm-undefined.txt   every undefined symbol of nvidia-uvm.o (the module's relocatable object, before modpost)
#   uvm-users.txt       "symbol object" for every object of nvidia-uvm that references it
#   uvm-conftest.txt    the conftest answers this kernel gave (conftest/*.h of the build), for comparison with ukc's
set -euo pipefail
T=$(cd "${1:?OGKM_TREE}" && pwd); K=$(cd "${2:?LINUX_HEADERS}" && pwd); O=$(mkdir -p "${3:?OUT_DIR}" && cd "$3" && pwd)
J=${4:-$(getconf _NPROCESSORS_ONLN)}
cd "$T/kernel-open"
[ -f nvidia/nv-kernel.o_binary ] || echo 'int nvg_u0_rm_placeholder;' | gcc -c -x c - -o nvidia/nv-kernel.o_binary
make -j"$J" SYSSRC="$K" SYSOUT="$K" NV_KERNEL_MODULES="nvidia nvidia-uvm" KBUILD_MODPOST_WARN=1 modules > "$O/build.log" 2>&1 \
  || { tail -30 "$O/build.log"; exit 1; }
nm -u nvidia-uvm.o | awk '{print $2}' | sort -u > "$O/uvm-undefined.txt"
for o in nvidia-uvm/*.o; do nm -u "$o" | awk -v f="$(basename "$o" .o)" '{print $2, f}'; done | sort -u > "$O/uvm-users.txt"
cat conftest/headers.h conftest/functions.h conftest/types.h conftest/symbols.h conftest/macros.h conftest/generic.h \
  2>/dev/null | grep -E '^#(define|undef)' | sort -u > "$O/uvm-conftest.txt"
echo "U0 nvidia-uvm.o undefined: $(wc -l < "$O/uvm-undefined.txt") (kernel $(basename "$K"))"
