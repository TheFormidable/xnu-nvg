#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# tools/test_k1_usb.sh PKG [CONFIG.plist]: kernel/k1/k1_usb.sh on a copy of a stick's
# config.plist (macOS; never the real EFI). PKG holds nvgrm/, nvgdisplay/ and hda/ (tanda_final.sh layout).
# tools/test_k1_usb.sh --simulado: the same on an empty package and a minimal config.plist made here (CI).
# A copy of k1_usb.sh runs with diskutil answered by a stub: the copied "stick" is a temporary folder.
set -u
X=$(cd "$(dirname "$0")/.." && pwd -P); PB=/usr/libexec/PlistBuddy
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
simulado() {   # kexts with only what k1_usb.sh checks (identifier, versions, SHA256SUMS) and a stick's config.plist
  local d k id i=0 c="$T/sim/config.plist" v=620.85.02 g=7C436110-AB2A-4BBB-A880-FE41995C9F82
  for k in nvgrm:XnuNvgRM:com.theformidable.xnu-nvg.NVGRM nvgdisplay:NVGDisplay:com.theformidable.xnu-nvg.NVGDisplay hda:VoodooHDA:org.voodoo.driver.VoodooHDA; do
    d=$T/sim/${k%%:*}; id=${k##*:}; k=${k#*:}; k=${k%%:*}; mkdir -p "$d/$k.kext/Contents/MacOS"; echo "$k" > "$d/$k.kext/Contents/MacOS/$k"
    $PB -c "Add :CFBundleIdentifier string $id" -c "Add :CFBundleVersion string $v" \
        -c "Add :OSBundleLibraries dict" -c "Add :OSBundleLibraries:com.theformidable.xnu-nvg.NVGRM string $v" "$d/$k.kext/Contents/Info.plist" >/dev/null
    (cd "$d" && find "$k.kext" -type f -exec shasum -a 256 {} + > SHA256SUMS)
  done
  $PB -c "Add :NVRAM dict" -c "Add :NVRAM:Add dict" -c "Add :NVRAM:Add:$g dict" -c "Add :NVRAM:Add:$g:boot-args string '-v -nvkmsnosmooth'" \
      -c "Add :NVRAM:Delete dict" -c "Add :NVRAM:Delete:$g array" -c "Add :NVRAM:Delete:$g:0 string boot-args" -c "Add :Kernel dict" -c "Add :Kernel:Add array" "$c" >/dev/null
  for k in Lilu SimpleHDA; do
    $PB -c "Add :Kernel:Add:$i dict" -c "Add :Kernel:Add:$i:BundlePath string $k.kext" -c "Add :Kernel:Add:$i:Enabled bool true" \
        -c "Add :Kernel:Add:$i:MinKernel string" "$c"; i=$((i+1))
  done
}
if [ "${1:-}" = --simulado ]; then simulado; set -- "$T/sim" "$T/sim/config.plist"; fi
P=$(cd "${1:?PKG}" && pwd -P); CFG=${2:-/Volumes/EFI/EFI/OC/config.plist}
[ -f "$CFG" ] || { echo "TEST_K1_USB SKIP: no $CFG"; exit 0; }
sed '/^set -u$/a\
diskutil() { case "$1 ${2:-}" in "info /") echo "  APFS Physical Store: disk1s2";; *) printf "  Protocol: USB\\n  Device Location: External\\n  Part of Whole: disk9\\n";; esac; }
' "$X/kernel/k1/k1_usb.sh" > "$T/k1_usb.sh"
mkdir -p "$T/root/kernel/k1"; mv "$T/k1_usb.sh" "$T/root/kernel/k1/"; export NVG_K1_BACKUP_DIR=$T/bk
n=0; f=0
fresh() { rm -rf "$T/v"; mkdir -p "$T/v/EFI/OC/Kexts"; : > "$T/v/EFI/OC/OpenCore.efi"; cp "$CFG" "$T/v/EFI/OC/config.plist"
  C=$T/v/EFI/OC/config.plist
  [ -f "$(dirname "$CFG")/xnvg-profile.txt" ] && cp "$(dirname "$CFG")/xnvg-profile.txt" "$T/v/EFI/OC/"
  sh=$(idx SimpleHDA.kext); [ -z "$sh" ] || { $PB -c "Set :Kernel:Add:$sh:MinKernel ''" "$C"; $PB -c "Set :Kernel:Add:$sh:Enabled true" "$C"; }
  cp "$C" "$T/c0"; :; }   # c0: the config as k1 finds it; a STOP must leave it so
k1() { bash "$T/root/kernel/k1/k1_usb.sh" "$@" "$T/v" > "$T/out" 2>&1; }
idx() { local i=0 m; m=$($PB -c "Print :Kernel:Add" "$C" | grep -c 'BundlePath = ')
  while [ $i -lt "$m" ]; do [ "$($PB -c "Print :Kernel:Add:$i:BundlePath" "$C")" = "$1" ] && { echo $i; return; }; i=$((i+1)); done; }
en() { local i; i=$(idx "$1"); [ -n "$i" ] && $PB -c "Print :Kernel:Add:$i:Enabled" "$C"; }
ok() { n=$((n+1)); if eval "$2"; then echo "ok   $1"; else f=$((f+1)); echo "FAIL $1"; sed 's/^/     /' "$T/out" | tail -5; fi; }
K="$P/nvgrm --display $P/nvgdisplay"
old() {   # an enabled audio entry left by an old package, and SimpleHDA turned off by it
  local i; i=$($PB -c "Print :Kernel:Add" "$C" | grep -c 'BundlePath = ')
  [ -n "$(idx NMHDA.kext)" ] || $PB -c "Add :Kernel:Add:$i dict" -c "Add :Kernel:Add:$i:BundlePath string NMHDA.kext" -c "Add :Kernel:Add:$i:Enabled bool true" "$C"
  $PB -c "Set :Kernel:Add:$(idx NMHDA.kext):Enabled true" "$C"; }
fresh; k1 k1 $K; old; k1 k1 $K; r=$?
ok "the audio entry of an old package is turned off" '[ $r = 0 ] && [ "$(en NMHDA.kext)" = false ]'
sh=$(idx SimpleHDA.kext)
if [ -n "$sh" ]; then
  $PB -c "Set :Kernel:Add:$sh:Enabled false" "$C"; sed -i '' 's/^disabled=.*/disabled=SimpleHDA.kext/' "$T/v/EFI/OC/xnvg-profile.txt"; k1 k1 $K; r=$?
  ok "SimpleHDA back on" '[ $r = 0 ] && [ "$(en SimpleHDA.kext)" = true ] && ! grep -q "^disabled=.*SimpleHDA" "$T/v/EFI/OC/xnvg-profile.txt"'
fi
bargs() { $PB -c "Print :NVRAM:Add:7C436110-AB2A-4BBB-A880-FE41995C9F82:boot-args" "$C"; }
fresh; k1 k1 $K; r=$?
ok "diagnostics by default, no -nvkmsnosmooth" '[ $r = 0 ] && case " $(bargs) " in *" -nvkmsnosmooth "*) false;; *" xnvgcrumb=1 "*) true;; *) false;; esac'
fresh; rm -f "$T/v/EFI/OC/xnvg-profile.txt"; $PB -c "Set :NVRAM:Add:7C436110-AB2A-4BBB-A880-FE41995C9F82:boot-args -nvkmsnosmooth mio=1" "$C"
NVG_K1_DIAG=0 k1 k1 $K; r=$?
ok "NVG_K1_DIAG=0: only xnvg=1 added, the user's own kept" '[ $r = 0 ] && [ "$(bargs)" = "mio=1 xnvg=1" ]'
if [ -d "$P/hda" ]; then   # VoodooHDA
  fresh; sh=$(idx SimpleHDA.kext); $PB -c "Set :Kernel:Add:$sh:MinKernel 25.0.0" "$C"; k1 k1 $K --hda "$P/hda"; r=$?
  ok "--hda: VoodooHDA on, old entry not on, SimpleHDA kept" '[ $r = 0 ] && [ "$(en VoodooHDA.kext)" = true ] && [ "$(en NMHDA.kext)" != true ] && [ "$(en SimpleHDA.kext)" = true ]'
  k1 k1 $K; r=$?; ok "k1 without --hda: VoodooHDA off" '[ $r = 0 ] && [ "$(en VoodooHDA.kext)" = false ]'
fi
[ $f = 0 ] && echo "TEST_K1_USB PASS $n/$n" || { echo "TEST_K1_USB FAIL $f/$n"; exit 1; }
