#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# tools/test_check_paquete.sh: tools/check_paquete.sh on fake packages (any OS; the kext symbol check is SKIP off macOS).
set -u
X=$(cd "$(dirname "$0")/.." && pwd -P); C=$X/tools/check_paquete.sh
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
n=0; f=0
want() { exp=$1; shift; n=$((n+1)); out=$(bash "$C" "$@" 2>&1); rc=$?
  case "$exp:$rc" in pass:0|fail:1) ;; *) f=$((f+1)); echo "FAIL $exp $*: rc=$rc"; echo "$out";; esac; }
mk() { rm -rf "$T/p"; mkdir -p "$T/p/nvgmetal/B.bundle/Contents/MacOS" "$T/p/tools"; echo 620.85.02 > "$T/p/DRIVER"
  printf '\177ELF....NVIDIA 620.85.02....' > "$T/p/nvgmetal/B.bundle/Contents/MacOS/lib.so"
  printf '#!/bin/sh\necho 620.70.06 is the baseline\n' > "$T/p/tools/x.sh"; chmod +x "$T/p/tools/x.sh"; }
mk; want pass "$T/p"
mk; printf '\177ELF..620.70.06..' > "$T/p/nvgmetal/B.bundle/Contents/MacOS/libcuda.so.1"; want fail "$T/p"
mk; : > "$T/p/nvgmetal/libnvidia-glcore.so.620.70.06"; want fail "$T/p"
mk; chmod -x "$T/p/tools/x.sh"; want fail "$T/p"
mk; mkdir -p "$T/p/payload"; mv "$T/p/DRIVER" "$T/p/payload/"; echo 620.70.06 > "$T/p/payload/DRIVER"; want fail "$T/p"
mk; mkdir -p "$T/q"; ln -s "$T/p/nvgmetal" "$T/q/m"; printf '\177ELF 620.70.06' > "$T/p/nvgmetal/z.so"; echo 620.85.02 > "$T/q/DRIVER"; want fail "$T/q"; rm -rf "$T/q"
mk; mkdir -p "$T/p/nvgrm"; want fail "$T/p"
want pass --fuente
[ $f = 0 ] && echo "TEST_CHECK_PAQUETE PASS $n/$n" || { echo "TEST_CHECK_PAQUETE FAIL $f/$n"; exit 1; }
