#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# tools/test_k1_usb_nmhda.sh PKG [CONFIG.plist [LILU.kext]]: kernel/k1/k1_usb.sh --nmhda on a copy of a stick's
# config.plist (macOS; never the real EFI). PKG holds nvgrm/, nvgdisplay/ and nmhda/ (tanda_final.sh layout).
# A copy of k1_usb.sh runs with diskutil answered by a stub: the copied "stick" is a temporary folder.
set -u
X=$(cd "$(dirname "$0")/.." && pwd -P); PB=/usr/libexec/PlistBuddy
P=$(cd "${1:?PKG}" && pwd -P); CFG=${2:-/Volumes/EFI/EFI/OC/config.plist}; LILU=${3:-$(dirname "$CFG")/Kexts/Lilu.kext}
[ -f "$CFG" ] && [ -d "$LILU" ] || { echo "TEST_K1_NMHDA SKIP: no $CFG or $LILU"; exit 0; }
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
sed '/^set -u$/a\
diskutil() { case "$1 ${2:-}" in "info /") echo "  APFS Physical Store: disk1s2";; *) printf "  Protocol: USB\\n  Device Location: External\\n  Part of Whole: disk9\\n";; esac; }
' "$X/kernel/k1/k1_usb.sh" > "$T/k1_usb.sh"
mkdir -p "$T/root/kernel/k1"; mv "$T/k1_usb.sh" "$T/root/kernel/k1/"; export NVG_K1_BACKUP_DIR=$T/bk
n=0; f=0
fresh() { rm -rf "$T/v"; mkdir -p "$T/v/EFI/OC/Kexts"; : > "$T/v/EFI/OC/OpenCore.efi"; cp "$CFG" "$T/v/EFI/OC/config.plist"
  cp -R "$LILU" "$T/v/EFI/OC/Kexts/"; C=$T/v/EFI/OC/config.plist
  [ -f "$(dirname "$CFG")/xnvg-profile.txt" ] && cp "$(dirname "$CFG")/xnvg-profile.txt" "$T/v/EFI/OC/"
  sh=$(idx SimpleHDA.kext); [ -z "$sh" ] || { $PB -c "Set :Kernel:Add:$sh:MinKernel ''" "$C"; $PB -c "Set :Kernel:Add:$sh:Enabled true" "$C"; }
  cp "$C" "$T/c0"; :; }   # c0: the config as k1 finds it; a STOP must leave it so
k1() { bash "$T/root/kernel/k1/k1_usb.sh" "$@" "$T/v" > "$T/out" 2>&1; }
idx() { local i=0 m; m=$($PB -c "Print :Kernel:Add" "$C" | grep -c 'BundlePath = ')
  while [ $i -lt "$m" ]; do [ "$($PB -c "Print :Kernel:Add:$i:BundlePath" "$C")" = "$1" ] && { echo $i; return; }; i=$((i+1)); done; }
en() { local i; i=$(idx "$1"); [ -n "$i" ] && $PB -c "Print :Kernel:Add:$i:Enabled" "$C"; }
ok() { n=$((n+1)); if eval "$2"; then echo "ok   $1"; else f=$((f+1)); echo "FAIL $1"; sed 's/^/     /' "$T/out" | tail -5; fi; }
K="$P/nvgrm --display $P/nvgdisplay"
fresh; k1 k1 $K --nmhda "$P/nmhda"; r=$?
ok "k1 --nmhda: rc 0, NMHDA on, SimpleHDA off" '[ $r = 0 ] && [ "$(en NMHDA.kext)" = true ] && [ "$(en SimpleHDA.kext)" = false ]'
ok "NMHDA after Lilu and AppleALC" '[ "$(idx NMHDA.kext)" -gt "$(idx Lilu.kext)" ] && [ "$(idx NMHDA.kext)" -gt "$(idx AppleALC.kext)" ]'
ok "NMHDA copied and SimpleHDA remembered" 'cmp -s "$P/nmhda/NMHDA.kext/Contents/MacOS/NMHDA" "$T/v/EFI/OC/Kexts/NMHDA.kext/Contents/MacOS/NMHDA" && grep -q "^disabled=.*SimpleHDA.kext" "$T/v/EFI/OC/xnvg-profile.txt"'
k1 k1 $K --nmhda "$P/nmhda"; r=$?
ok "k1 --nmhda twice: one NMHDA entry" '[ $r = 0 ] && [ "$($PB -c "Print :Kernel:Add" "$C" | grep -c "BundlePath = NMHDA.kext")" = 1 ]'
k1 k1 $K; r=$?
ok "k1 without --nmhda: NMHDA off, SimpleHDA back on" '[ $r = 0 ] && [ "$(en NMHDA.kext)" = false ] && [ "$(en SimpleHDA.kext)" = true ] && ! grep -q "^disabled=.*SimpleHDA" "$T/v/EFI/OC/xnvg-profile.txt"'
k1 k1 $K --nmhda "$P/nmhda"; k1 uvm; r=$?
ok "uvm: NMHDA off, SimpleHDA back on" '[ $r = 0 ] && [ "$(en NMHDA.kext)" = false ] && [ "$(en SimpleHDA.kext)" = true ]'
fresh; sh=$(idx SimpleHDA.kext); $PB -c "Set :Kernel:Add:$sh:MinKernel 25.0.0" "$C"; $PB -c "Set :Kernel:Add:$sh:Enabled false" "$C"
k1 k1 $K --nmhda "$P/nmhda"; r=$?
ok "Tahoe-only SimpleHDA goes on with NMHDA" '[ $r = 0 ] && [ "$(en NMHDA.kext)" = true ] && [ "$(en SimpleHDA.kext)" = true ] && ! grep -q "^disabled=.*SimpleHDA" "$T/v/EFI/OC/xnvg-profile.txt"'
fresh; k1 k1 $K --nmhda "$P/nmhda" --with -nmhdaoff; r=$?
ok "--with -nmhdaoff in boot-args" '[ $r = 0 ] && grep -q "boot-args:.*-nmhdaoff" "$T/out"'
fresh; k1 k1 $K --with -nmhdaoff; r=$?
ok "-nmhdaoff without --nmhda refused" '[ $r != 0 ] && cmp -s "$T/c0" "$C"'
fresh; $PB -c "Set :Kernel:Add:$(idx Lilu.kext):Enabled false" "$C"; cp "$C" "$T/c0"; k1 k1 $K --nmhda "$P/nmhda"; r=$?
ok "Lilu disabled: STOP, config untouched" '[ $r != 0 ] && grep -q "Lilu.kext is in Kernel > Add but disabled" "$T/out" && cmp -s "$T/c0" "$C"'
fresh; $PB -c "Delete :Kernel:Add:$(idx Lilu.kext)" "$C"; cp "$C" "$T/c0"; k1 k1 $K --nmhda "$P/nmhda"; r=$?
ok "no Lilu: STOP, config untouched" '[ $r != 0 ] && grep -q "no Lilu.kext in Kernel > Add" "$T/out" && cmp -s "$T/c0" "$C"'
fresh; $PB -c "Set :CFBundleVersion 1.1.0" "$T/v/EFI/OC/Kexts/Lilu.kext/Contents/Info.plist"; k1 k1 $K --nmhda "$P/nmhda"; r=$?
ok "Lilu older than NMHDA asks: STOP" '[ $r != 0 ] && grep -q "NMHDA needs Lilu" "$T/out" && cmp -s "$T/c0" "$C"'
fresh; cp -R "$P/nmhda" "$T/nm"; printf x >> "$T/nm/NMHDA.kext/Contents/MacOS/NMHDA"; k1 k1 $K --nmhda "$T/nm"; r=$?
ok "NMHDA not matching SHA256SUMS: STOP" '[ $r != 0 ] && cmp -s "$T/c0" "$C"'; rm -rf "$T/nm"
bargs() { $PB -c "Print :NVRAM:Add:7C436110-AB2A-4BBB-A880-FE41995C9F82:boot-args" "$C"; }
fresh; k1 k1 $K; r=$?
ok "diagnostics by default, no -nvkmsnosmooth" '[ $r = 0 ] && case " $(bargs) " in *" -nvkmsnosmooth "*) false;; *" xnvgcrumb=1 "*) true;; *) false;; esac'
fresh; rm -f "$T/v/EFI/OC/xnvg-profile.txt"; $PB -c "Set :NVRAM:Add:7C436110-AB2A-4BBB-A880-FE41995C9F82:boot-args -nvkmsnosmooth mio=1" "$C"
NVG_K1_DIAG=0 k1 k1 $K; r=$?
ok "NVG_K1_DIAG=0: only xnvg=1 added, the user's own kept" '[ $r = 0 ] && [ "$(bargs)" = "mio=1 xnvg=1" ]'
ab() { $PB -c 'Print :Booter:Quirks:ResizeAppleGpuBars' "$C"; }
fresh; $PB -c 'Set :Booter:Quirks:ResizeAppleGpuBars 0' "$C"; NVG_K1_APPLEBARS=-1 k1 k1 $K; r=$?
ok "NVG_K1_APPLEBARS=-1: set" '[ $r = 0 ] && [ "$(ab)" = -1 ]'
k1 uvm; r=$?; ok "uvm: the old ResizeAppleGpuBars back" '[ $r = 0 ] && [ "$(ab)" = 0 ]'
if [ -d "$P/hda" ]; then   # VoodooHDA instead of NMHDA
  fresh; sh=$(idx SimpleHDA.kext); $PB -c "Set :Kernel:Add:$sh:MinKernel 25.0.0" "$C"; k1 k1 $K --hda "$P/hda"; r=$?
  ok "--hda: VoodooHDA on, NMHDA not on, SimpleHDA kept" '[ $r = 0 ] && [ "$(en VoodooHDA.kext)" = true ] && [ "$(en NMHDA.kext)" != true ] && [ "$(en SimpleHDA.kext)" = true ]'
  k1 k1 $K; r=$?; ok "k1 without --hda: VoodooHDA off" '[ $r = 0 ] && [ "$(en VoodooHDA.kext)" = false ]'
  fresh; cp "$C" "$T/c0"; k1 k1 $K --hda "$P/hda" --nmhda "$P/nmhda"; r=$?; ok "--hda with --nmhda refused" '[ $r != 0 ] && cmp -s "$T/c0" "$C"'
fi
[ $f = 0 ] && echo "TEST_K1_NMHDA PASS $n/$n" || { echo "TEST_K1_NMHDA FAIL $f/$n"; exit 1; }
