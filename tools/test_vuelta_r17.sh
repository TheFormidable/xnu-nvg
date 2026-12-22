#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# tools/test_vuelta_r17.sh NEW OLD [CONFIG.plist]: on a COPY of the stick (never the real EFI), install NEW the way
# tools/tanda_final.sh does (k1_usb.sh k1 + --display + --nmhda, then b2_usb.sh), then OLD without nmhda (the way back),
# and check the stick ends exactly as it is now: same Kernel > Add (enabled), same boot-args, same XnuNvgRM/NVGDisplay.
set -u
X=$(cd "$(dirname "$0")/.." && pwd -P); PB=/usr/libexec/PlistBuddy
N=$(cd "${1:?NEW}" && pwd -P); O=$(cd "${2:?OLD}" && pwd -P); CFG=${3:-/Volumes/EFI/EFI/OC/config.plist}; KX=$(dirname "$CFG")/Kexts
[ -f "$CFG" ] && [ -d "$KX" ] || { echo "TEST_VUELTA SKIP: no $CFG"; exit 0; }
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
sed '/^set -u$/a\
diskutil() { case "$1 ${2:-}" in "info /") echo "  APFS Physical Store: disk1s2";; *) printf "  Protocol: USB\\n  Device Location: External\\n  Part of Whole: disk9\\n";; esac; }
' "$X/kernel/k1/k1_usb.sh" > "$T/k1_usb.sh"; mkdir -p "$T/root/kernel/k1"; mv "$T/k1_usb.sh" "$T/root/kernel/k1/"
export NVG_K1_BACKUP_DIR=$T/bk
mkdir -p "$T/v/EFI/OC"; : > "$T/v/EFI/OC/OpenCore.efi"; cp "$CFG" "$T/v/EFI/OC/config.plist"; cp -R "$KX" "$T/v/EFI/OC/"
[ -f "$(dirname "$CFG")/xnvg-profile.txt" ] && cp "$(dirname "$CFG")/xnvg-profile.txt" "$T/v/EFI/OC/"
C=$T/v/EFI/OC/config.plist; K=$T/v/EFI/OC/Kexts
state() { local i=0 m; m=$($PB -c "Print :Kernel:Add" "$C" | grep -c 'BundlePath = ')
  while [ $i -lt "$m" ]; do echo "$($PB -c "Print :Kernel:Add:$i:BundlePath" "$C") $($PB -c "Print :Kernel:Add:$i:Enabled" "$C")"; i=$((i+1)); done
  $PB -c "Print :NVRAM:Add:7C436110-AB2A-4BBB-A880-FE41995C9F82:boot-args" "$C"
  for k in XnuNvgRM NVGDisplay; do shasum -a 256 "$K/$k.kext/Contents/MacOS/$k" | cut -c1-16; done; }
n=0; f=0; ok() { n=$((n+1)); if eval "$2"; then echo "ok   $1"; else f=$((f+1)); echo "FAIL $1"; tail -5 "$T/out" | sed 's/^/     /'; fi; }
state > "$T/hoy"
bash "$T/root/kernel/k1/k1_usb.sh" k1 "$N/nvgrm" --display "$N/nvgdisplay" --nmhda "$N/nmhda" "$T/v" > "$T/out" 2>&1; r1=$?
bash "$X/tools/install/b2_usb.sh" --file "$C" "$K" >> "$T/out" 2>&1; r2=$?
state > "$T/nuevo"
ok "instalar NEW: rc 0, NMHDA on, SimpleHDA off" '[ $r1 = 0 ] && [ $r2 = 0 ] && grep -q "^NMHDA.kext true" "$T/nuevo" && grep -q "^SimpleHDA.kext false" "$T/nuevo"'
ok "NEW: NVGDisplay de NEW en el stick" 'cmp -s "$N/nvgdisplay/NVGDisplay.kext/Contents/MacOS/NVGDisplay" "$K/NVGDisplay.kext/Contents/MacOS/NVGDisplay"'
ok "NEW: NMHDA de NEW en el stick" 'cmp -s "$N/nmhda/NMHDA.kext/Contents/MacOS/NMHDA" "$K/NMHDA.kext/Contents/MacOS/NMHDA"'
ok "NEW: sin boot-args amfi" '! grep -q amfi "$T/nuevo"'
bash "$T/root/kernel/k1/k1_usb.sh" k1 "$O/nvgrm" --display "$O/nvgdisplay" "$T/v" > "$T/out" 2>&1; r1=$?
bash "$X/tools/install/b2_usb.sh" --file "$C" "$K" >> "$T/out" 2>&1; r2=$?
state > "$T/vuelta"
ok "vuelta atrás: rc 0" '[ $r1 = 0 ] && [ $r2 = 0 ]'
ok "vuelta atrás = estado de hoy (Kernel > Add, boot-args, XnuNvgRM, NVGDisplay)" 'cmp -s "$T/hoy" "$T/vuelta" || { diff "$T/hoy" "$T/vuelta" > "$T/out"; false; }'
echo "TEST_VUELTA $([ $f = 0 ] && echo PASS || echo FAIL) $((n-f))/$n"; [ $f = 0 ]
