#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# U1 (K-UVM) gate: compile NVIDIA's nvidia-uvm from the selected supported OGKM tag (unmodified) against ukc, our own
# Linux compatibility layer, as x86_64 macOS kernel objects; then list what the objects still leave undefined.
# Cloud or Mac, no GPU; nothing is linked into a kext and nothing is loaded.
#
#   kernel/uvm/ukc/build_uvm_ukc.sh OGKM_TREE OUT_DIR [JOBS] [SOURCE...]
#
# The include path is ukc/include first, then NVIDIA's common/inc and nvidia-uvm: every <linux/...>, <asm/...>,
# <generated/...> and conftest/*.h header comes from ukc, none from a Linux tree. The defines are those of NVIDIA's
# Kbuild for nvidia-uvm (same -D set as the Linux build of U0), so the sources take the same paths except where ukc's
# conftest answers say XNU lacks a feature.
# Then ukc's own sources (src/*.c) are compiled the same way and the whole set is checked as a link would see it:
#   OUT_DIR/undefined.txt   what nvidia-uvm and nv_uvm_interface.c need from outside themselves
#   OUT_DIR/link-needs.txt  what is still undefined with ukc added; every name must be in u2-symbols.txt (the XNU
#                           kernel, NVGRM's nvxnu_kpi, and the RM side tramo U2 links)
#   OUT_DIR/collisions.txt  globals ukc defines that the kernel also defines (D-K23): the C runtime names libkern
#                           exports, the kernel binary when present (Mac), and XNU_EXPORTS (a file of exported names,
#                           one per line, without the leading underscore) when given
# Exit status 0 only when every source compiles, nothing undefined is outside u2-symbols.txt and nothing collides.
set -uo pipefail
T=$(cd "${1:?OGKM_TREE}" && pwd); O=$(mkdir -p "${2:?OUT_DIR}" && cd "$2" && pwd); J=${3:-$(getconf _NPROCESSORS_ONLN)}
shift 3 2>/dev/null || shift $#
U=$(cd "$(dirname "$0")" && pwd)
S=$T/kernel-open/nvidia-uvm
VER=$(sed -n 's/^NVIDIA_VERSION *= *//p' "$T/version.mk")
case "$VER" in 620.70.06|620.85.02) ;; *) echo "unsupported OGKM version: $VER" >&2; exit 2;; esac
if [ "$(uname -s)" = Darwin ]; then CC="xcrun clang -arch x86_64 -mmacosx-version-min=13.0"; NM="xcrun nm"
else CC="clang -target x86_64-apple-macos13"; NM=llvm-nm; command -v llvm-nm >/dev/null || NM=$(ls /usr/bin/llvm-nm-* 2>/dev/null | tail -1); fi
FLAGS="-std=gnu11 -mkernel -mno-red-zone -mno-mmx -mno-sse -mno-sse2 -msoft-float -fno-blocks -ffreestanding -nostdinc -fno-builtin -fno-common -fno-strict-aliasing -funsigned-char
 -fshort-wchar -fno-delete-null-pointer-checks -O2 -g0
 -D__KERNEL__ -DMODULE -DNVRM -DNV_VERSION_STRING=\"$VER\" -DNV_FILESYSTEM_ACCESS_AVAILABLE=1 -DNV_UVM_ENABLE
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
# one compile per source, J at a time. No xargs -I: BSD xargs (macOS) refuses a substituted line over 255 bytes.
cat > "$O/cc1.sh" <<EOC
b=\$(basename "\$1" .c)
if ${NVG_CCACHE:-} $CC $(echo $FLAGS) -c "$S/\$1" -o "$O/obj/\$b.o" 2> "$O/err/\$b.txt"; then echo ok > "$O/err/\$b.ok"; else rm -f "$O/err/\$b.ok"; fi
EOC
printf '%s\n' "${SRCS[@]}" | xargs -P "$J" -n 1 sh "$O/cc1.sh"
# NVIDIA's kernel-open/nvidia/nv_uvm_interface.c (MIT, unmodified; K-UVM §7) builds with nvidia.ko's defines
NVFLAGS=$(echo $FLAGS | sed -e 's/-DNVIDIA_UVM_ENABLED//' -e 's/-DKBUILD_MODNAME=\\"nvidia_uvm\\"/-DKBUILD_MODNAME=\\"nvidia\\"/' \
          -e "s#-I$S#-I$T/kernel-open/nvidia#")
if [ ${#SRCS[@]} -gt 0 ] && [ -z "${UKC_ONLY_UVM:-}" ]; then
  b=nv_uvm_interface
  if sh -c "$CC $NVFLAGS -DNDEBUG -c $T/kernel-open/nvidia/$b.c -o $O/obj/$b.o" 2> "$O/err/$b.txt"; then echo ok > "$O/err/$b.ok"
  else rm -f "$O/err/$b.ok"; fi
  SRCS+=("../nvidia/$b.c")
fi
ok=$(ls "$O"/err/*.ok 2>/dev/null | wc -l); n=${#SRCS[@]}
echo "U1 nvidia-uvm $VER compiled against ukc: $ok/$n"
for s in "${SRCS[@]}"; do
  b=$(basename "$s" .c)
  if [ ! -f "$O/err/$b.ok" ]; then
    echo "  FAIL $s ($(grep -c 'error:' "$O/err/$b.txt") errors)"
    sed -n '1,100p' "$O/err/$b.txt"
  fi
done
if [ "$ok" -gt 0 ]; then
  $NM -u "$O"/obj/*.o 2>/dev/null | awk 'NF==2{print $2} NF==1&&$1!~/:$/{print $1}' | sed 's/^_//' | sort -u > "$O/u.txt"
  $NM -g --defined-only "$O"/obj/*.o 2>/dev/null | awk 'NF==3{print $3}' | sed 's/^_//' | sort -u > "$O/d.txt"
  comm -23 "$O/u.txt" "$O/d.txt" > "$O/undefined.txt"; echo "undefined outside nvidia-uvm: $(wc -l < "$O/undefined.txt")"
fi
[ "$ok" -eq "$n" ] || exit 1

# ukc itself, as kernel objects, against NVGRM's KPI header
mkdir -p "$O/ukc"; X=$(cd "$U/../../xnu/include" && pwd); ukc_fail=0
for f in "$U"/src/*.c; do
  b=$(basename "$f" .c)
  sh -c "$CC $(echo $FLAGS | sed -e 's/-DKBUILD_MODNAME=\\"nvidia_uvm\\"/-DKBUILD_MODNAME=\\"ukc\\"/') -I$X -Wextra \
    -Wno-unused-parameter -Werror -c $f -o $O/ukc/$b.o" 2> "$O/err/ukc_$b.txt" || { echo "  FAIL ukc/src/$b.c"; ukc_fail=1; }
done
# K-UVM §10: the table of nvidia-uvm's module parameters, from the records module_param left in the objects
# (ukc/module.h); module_init applies it from boot-args (src/ukc_params.c) before uvm_init
mkdir -p "$O/gen"
params=($($NM -g --defined-only "$O"/obj/*.o 2>/dev/null | awk 'NF==3{print $3}' | sed 's/^_//' | grep '^ukc_param__' | sort -u))
{ echo '/* Generated by kernel/uvm/ukc/build_uvm_ukc.sh from the module_param records of nvidia-uvm: do not edit. */'
  echo '#include "ukc_internal.h"'
  for p in ${params[@]+"${params[@]}"}; do echo "extern const struct ukc_param $p;"; done
  echo 'static const struct ukc_param *const ukc_param_table[] = {'
  for p in ${params[@]+"${params[@]}"}; do echo "    &$p,"; done
  echo '    NULL'
  echo '};'
  echo 'void ukc_params_load(void) { ukc_params_apply(ukc_param_table); }'
} > "$O/gen/ukc_params_table.c"
echo "module parameters: ${#params[@]} (nvidia_uvm.<name>= in boot-args)"
sh -c "$CC $(echo $FLAGS | sed -e 's/-DKBUILD_MODNAME=\\"nvidia_uvm\\"/-DKBUILD_MODNAME=\\"ukc\\"/') -I$U/src -I$X -Wextra \
  -Wno-unused-parameter -Werror -c $O/gen/ukc_params_table.c -o $O/ukc/ukc_params_table.o" 2> "$O/err/ukc_params_table.txt" \
  || { echo "  FAIL gen/ukc_params_table.c"; ukc_fail=1; }
# U2: the backend NVGRM links instead of kernel/xnu/src/nvxnu_uvm_absent.c (kernel/uvm/glue), with nvidia.ko's flags
for f in "$U"/../glue/*.c; do
  b=$(basename "$f" .c)
  sh -c "$CC $NVFLAGS -I$U/src -I$X -Wextra -Wno-unused-parameter -Werror -c $f -o $O/ukc/$b.o" 2> "$O/err/ukc_$b.txt" \
    || { echo "  FAIL uvm/glue/$b.c"; ukc_fail=1; }
done
[ "$ukc_fail" = 0 ] || exit 1
echo "ukc compiled: $(ls "$O"/ukc/*.o | wc -l) sources (with the U2 glue)"
$NM -u "$O"/obj/*.o "$O"/ukc/*.o 2>/dev/null | awk 'NF==2{print $2} NF==1&&$1!~/:$/{print $1}' | sed 's/^_//' | sort -u > "$O/u-all.txt"
$NM -g --defined-only "$O"/obj/*.o "$O"/ukc/*.o 2>/dev/null | awk 'NF==3{print $3}' | sed 's/^_//' | sort -u > "$O/d-all.txt"
comm -23 "$O/u-all.txt" "$O/d-all.txt" > "$O/link-needs.txt"
grep -v '^#' "$U/u2-symbols.txt" | sed '/^$/d' > "$O/allowed.txt"
: > "$O/link-unexpected.txt"
while read -r s; do
  okk=0
  while read -r a; do case "$s" in $a) okk=1; break;; esac; done < "$O/allowed.txt"
  [ "$okk" = 1 ] || echo "$s" >> "$O/link-unexpected.txt"
done < "$O/link-needs.txt"
nun=$(wc -l < "$O/link-unexpected.txt" | tr -d ' ')
echo "link check: $(wc -l < "$O/link-needs.txt" | tr -d ' ') names left for the kernel, NVGRM and U2; outside u2-symbols.txt: $nun"
[ "$nun" = 0 ] || { sed 's/^/  unexpected: /' "$O/link-unexpected.txt" | head -40; exit 1; }
# D-K23: ukc must not define a global the kernel also defines
$NM -g --defined-only "$O"/ukc/*.o 2>/dev/null | awk 'NF==3{print $3}' | sed 's/^_//' | sort -u > "$O/ukc-defined.txt"
{ printf '%s\n' memset memcpy memmove memcmp bzero bcopy bcmp strlen strnlen strcmp strncmp strcpy strncpy strlcpy \
    strlcat strchr strrchr strstr strsep strtol strtoul snprintf vsnprintf scnprintf sprintf printf vprintf kprintf IOLog \
    IOLogv panic PE_parse_boot_argn _os_log_internal __stack_chk_fail __stack_chk_guard msleep tsleep wakeup qsort random
  for k in /System/Library/Kernels/kernel "${KERNEL_BIN:-}"; do
    if [ -f "$k" ]; then $NM -gU "$k" 2>/dev/null | awk '{print $NF}' | sed 's/^_//' || true; fi; done
  if [ -n "${XNU_EXPORTS:-}" ] && [ -f "$XNU_EXPORTS" ]; then cat "$XNU_EXPORTS"; fi
} | sort -u > "$O/kernel-defined.txt"
comm -12 "$O/ukc-defined.txt" "$O/kernel-defined.txt" > "$O/collisions.txt"
ncol=$(wc -l < "$O/collisions.txt" | tr -d ' ')
echo "D-K23 globals ukc shares with the kernel: $ncol $(head -8 "$O/collisions.txt" | tr '\n' ' ')"
[ "$ncol" = 0 ]
