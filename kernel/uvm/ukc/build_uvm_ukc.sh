#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# U1 (K-UVM) gate: compile NVIDIA's nvidia-uvm 620.70.06 (kernel-open/nvidia-uvm, unmodified) against ukc, our own
# Linux compatibility layer, as x86_64 macOS kernel objects; then list what the objects still leave undefined.
# Cloud or Mac, no GPU; nothing is linked into a kext and nothing is loaded.
#
#   kernel/uvm/ukc/build_uvm_ukc.sh OGKM_TREE OUT_DIR [JOBS] [SOURCE...]
#
# The include path is ukc/include first, then NVIDIA's common/inc and nvidia-uvm: every <linux/...>, <asm/...>,
# <generated/...> and conftest/*.h header comes from ukc, none from a Linux tree. The defines are those of NVIDIA's
# Kbuild for nvidia-uvm (same -D set as the Linux build of U0), so the sources take the same paths except where ukc's
# conftest answers say XNU lacks a feature.
# Exit status 0 only when every source compiles. OUT_DIR/undefined.txt: symbols the objects need from outside
# nvidia-uvm (ukc, nv_uvm_interface and the XNU kernel provide them; tramo U2 links them).
set -uo pipefail
T=$(cd "${1:?OGKM_TREE}" && pwd); O=$(mkdir -p "${2:?OUT_DIR}" && cd "$2" && pwd); J=${3:-$(getconf _NPROCESSORS_ONLN)}
shift 3 2>/dev/null || shift $#
U=$(cd "$(dirname "$0")" && pwd)
S=$T/kernel-open/nvidia-uvm
if [ "$(uname -s)" = Darwin ]; then CC="xcrun clang -arch x86_64 -mmacosx-version-min=13.0"; NM="xcrun nm"
else CC="clang -target x86_64-apple-macos13"; NM=llvm-nm; command -v llvm-nm >/dev/null || NM=$(ls /usr/bin/llvm-nm-* 2>/dev/null | tail -1); fi
FLAGS="-std=gnu11 -mkernel -fno-blocks -ffreestanding -nostdinc -fno-builtin -fno-common -fno-strict-aliasing -funsigned-char
 -fshort-wchar -fno-delete-null-pointer-checks -O2 -g0
 -D__KERNEL__ -DMODULE -DNVRM -DNV_VERSION_STRING=\"620.70.06\" -DNV_FILESYSTEM_ACCESS_AVAILABLE=1 -DNV_UVM_ENABLE
 -DNV_SPECTRE_V2=0 -DNV_KERNEL_INTERFACE_LAYER -DNVIDIA_UVM_ENABLED -DNVIDIA_UNDEF_LEGACY_BIT_MACROS -DLinux -D__linux__
 -DKBUILD_MODNAME=\"nvidia_uvm\" -DNV_UKC
 -I$U/include -I$T/kernel-open/common/inc -I$S
 -Wall -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable -Wno-sign-compare -Wno-pointer-sign
 -Wno-missing-field-initializers -Wno-unknown-warning-option -Wno-gnu-variable-sized-type-not-at-end
 -Wno-address-of-packed-member -Wno-unused-const-variable -Wno-tautological-constant-out-of-range-compare
 -Werror=implicit-function-declaration -Werror=implicit-int -Werror=incompatible-pointer-types -Werror=return-type
 -Werror=int-conversion -Werror=undef"
if [ $# -gt 0 ]; then SRCS=("$@"); else
  SRCS=($(sed -n 's/^NVIDIA_UVM_SOURCES += nvidia-uvm\///p' "$S/nvidia-uvm-sources.Kbuild")); fi
mkdir -p "$O/obj" "$O/err"
printf '%s\n' "${SRCS[@]}" | xargs -P "$J" -I{} sh -c '
  b=$(basename {} .c)
  if '"$CC $(echo $FLAGS)"' -c "'"$S"'/{}" -o "'"$O"'/obj/$b.o" 2> "'"$O"'/err/$b.txt"; then echo ok > "'"$O"'/err/$b.ok"; else rm -f "'"$O"'/err/$b.ok"; fi'
ok=$(ls "$O"/err/*.ok 2>/dev/null | wc -l); n=${#SRCS[@]}
echo "U1 nvidia-uvm compiled against ukc: $ok/$n"
for s in "${SRCS[@]}"; do b=$(basename "$s" .c); [ -f "$O/err/$b.ok" ] || echo "  FAIL $s ($(grep -c 'error:' "$O/err/$b.txt") errors)"; done
if [ "$ok" -gt 0 ]; then
  $NM -u "$O"/obj/*.o 2>/dev/null | awk 'NF==2{print $2} NF==1&&$1!~/:$/{print $1}' | sed 's/^_//' | sort -u > "$O/u.txt"
  $NM -g --defined-only "$O"/obj/*.o 2>/dev/null | awk 'NF==3{print $3}' | sed 's/^_//' | sort -u > "$O/d.txt"
  comm -23 "$O/u.txt" "$O/d.txt" > "$O/undefined.txt"; echo "undefined outside nvidia-uvm: $(wc -l < "$O/undefined.txt")"
fi
[ "$ok" -eq "$n" ]
