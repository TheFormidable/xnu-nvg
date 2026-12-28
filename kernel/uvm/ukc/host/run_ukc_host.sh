#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# K-UVM U1: build ukc (kernel/uvm/ukc/src) for the host and run its tests under ASan and UBSan, on the pthread stand-in
# for nvxnu_kpi.h (kernel/xnu/host/nvxnu_kpi_host.c) and host/ukc_kpi_host.c. No GPU, no NVIDIA code, no OGKM tree.
#   kernel/uvm/ukc/host/run_ukc_host.sh [OUT_DIR]
set -euo pipefail
H=$(cd "$(dirname "$0")" && pwd); U=$(cd "$H/.." && pwd); X=$(cd "$U/../../xnu" && pwd)
O=${1:-$(mktemp -d)}; mkdir -p "$O"; O=$(cd "$O" && pwd)
CC=${CC:-gcc}   # gcc's ASan runtime is the one usually installed with it
SAN="-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -g -O1"
UKC="-std=gnu11 -ffreestanding -nostdinc -fno-builtin -fno-common -fno-strict-aliasing -funsigned-char
     -D__KERNEL__ -DNV_UKC -I$U/include -I$X/include
     -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare -Wno-missing-field-initializers -Werror"
objs=()
for f in "$U"/src/*.c "$H/test_ukc.c"; do
  o="$O/$(basename "$f" .c).o"
  $CC $SAN $UKC -c "$f" -o "$o"
  objs+=("$o")
done
$CC $SAN -Wall -Werror -I "$X/include" -c "$X/host/nvxnu_kpi_host.c" -o "$O/nvxnu_kpi_host.o"
$CC $SAN -Wall -Werror -I "$X/include" -c "$H/ukc_kpi_host.c" -o "$O/ukc_kpi_host.o"
$CC $SAN -o "$O/test_ukc" "${objs[@]}" "$O/nvxnu_kpi_host.o" "$O/ukc_kpi_host.o" -lpthread
if command -v timeout >/dev/null 2>&1; then
  timeout 300 "$O/test_ukc"
else
  python3 - "$O/test_ukc" <<'PY'
import subprocess
import sys

try:
    result = subprocess.run([sys.argv[1]], timeout=300)
except subprocess.TimeoutExpired:
    print("test_ukc timed out after 300 seconds", file=sys.stderr)
    raise SystemExit(124)
raise SystemExit(result.returncode)
PY
fi
