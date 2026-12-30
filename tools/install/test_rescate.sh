#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# tools/rescate.sh on a fake /Volumes: what it sets aside, that deshacer.sh puts it all back, and the empty case.
set -u
X=$(cd "$(dirname "$0")/../.." && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT; fail=0
ok() { if eval "$2"; then echo "PASS $1"; else echo "FAIL $1"; fail=1; fi; }
D="$T/os - Datos"
mkdir -p "$D/Library/Extensions/NVGAccelerator.kext" "$D/Library/Extensions/Otro.kext" "$D/Library/GPUBundles/NVGMetal.bundle" \
  "$D/Library/GPUBundles/xnu-nvg-vk" "$D/Library/KernelCollections" "$D/Library/Logs/DiagnosticReports" "$T/otro"
: > "$D/Library/KernelCollections/AuxiliaryKernelExtensions.kc"; : > "$D/Library/Logs/DiagnosticReports/a.panic"
antes=$(cd "$D" && find Library | LC_ALL=C sort)
out=$(NVG_RESCATE_DIR=$T bash "$X/tools/rescate.sh"); rc=$?
ok "sale bien" '[ $rc = 0 ]'
ok "aparta el driver y la colección" '[ ! -e "$D/Library/Extensions/NVGAccelerator.kext" ] && [ ! -e "$D/Library/GPUBundles/NVGMetal.bundle" ] && [ ! -e "$D/Library/KernelCollections/AuxiliaryKernelExtensions.kc" ]'
ok "no toca lo ajeno ni el Vulkan de las apps" '[ -d "$D/Library/Extensions/Otro.kext" ] && [ -d "$D/Library/GPUBundles/xnu-nvg-vk" ]'
R=$(ls -d "$D"/Users/Shared/xnu-nvg/rescate-*)
ok "guarda los informes" '[ -f "$R/informes/a.panic" ]'
bash "$R/deshacer.sh"
ok "deshacer lo repone todo" '[ "$(cd "$D" && find Library | LC_ALL=C sort)" = "$antes" ]'
E=$(mktemp -d); NVG_RESCATE_DIR=$E bash "$X/tools/rescate.sh" >/dev/null; rc=$?; rm -rf "$E"
ok "sin driver no cambia nada y lo dice" '[ $rc = 1 ]'
[ $fail = 0 ] && echo "TEST_RESCATE PASS" || { echo "TEST_RESCATE FAIL"; exit 1; }
