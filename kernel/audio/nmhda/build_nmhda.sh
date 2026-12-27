#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# build_nmhda.sh OUT: NMHDA.kext with nothing prepared by hand: fetches the pinned Lilu DEBUG SDK (checked by SHA-256) and
# acidanthera's MacKernelSDK (a fixed commit) into vendor-local, then build.sh. OUT/lilu/Lilu.kext is left for check_paquete.
set -euo pipefail
H=$(cd "$(dirname "$0")" && pwd); X=$(cd "$H/../../.." && pwd)
OUT=${1:?uso: build_nmhda.sh OUT}; mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
V=$X/vendor-local; mkdir -p "$V"
Z=$V/Lilu-1.7.1-DEBUG.zip
[ -f "$Z" ] || curl -fsSL -o "$Z" https://github.com/acidanthera/Lilu/releases/download/1.7.1/Lilu-1.7.1-DEBUG.zip
echo "36112ccddb0338a10a445d222f9a81e6eb567aaa596374d9c7420ce62c2fa995  $Z" | shasum -a 256 -c --quiet
rm -rf "$OUT/lilu"; mkdir -p "$OUT/lilu"; unzip -q "$Z" 'Lilu.kext/*' -d "$OUT/lilu"
K=$V/MacKernelSDK; C=3f750085caa17ec3a7880f11c11bf4f48cd6a164
[ -d "$K/.git" ] || git init -q "$K"
[ "$(git -C "$K" rev-parse -q --verify HEAD 2>/dev/null)" = "$C" ] || { git -C "$K" fetch -q --depth 1 https://github.com/acidanthera/MacKernelSDK "$C" && git -C "$K" checkout -qf "$C"; }
bash "$H/build.sh" "$OUT/lilu/Lilu.kext" "$K" "$OUT"
