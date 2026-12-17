#!/bin/bash
# b2_usb.sh: apply B2 (docs/B2-AMFI.md) to the K1 stick's OpenCore config, AFTER `tanda_final.sh instalar`
# (k1_usb.sh k1 rewrites boot-args from the stick's saved profile, which still has amfi_get_out_of_my_way=0x1).
#   b2_usb.sh [VOLUME]      edit VOLUME/EFI/OC/config.plist (default /Volumes/EFI); keeps config.plist.antes-b2
#   b2_usb.sh --file PLIST  edit PLIST in place (to prepare a copy; no backup)
# Changes: Kernel > Add gets Lilu -> AMFIAnchor -> AnchorInjector enabled in that order, AMFIPass disabled;
# boot-args lose amfi_get_out_of_my_way=* and amfi=*. Nothing else. Way back: cp config.plist.antes-b2 config.plist.
set -u
PB=/usr/libexec/PlistBuddy; G=7C436110-AB2A-4BBB-A880-FE41995C9F82
die() { echo "B2_USB FAIL $*" >&2; exit 1; }
if [ "${1:-}" = --file ]; then C=${2:?--file PLIST}; K=${3:-/Volumes/EFI/EFI/OC/Kexts}; BACKUP=0
else V=${1:-/Volumes/EFI}; C=$V/EFI/OC/config.plist; K=$V/EFI/OC/Kexts; BACKUP=1; fi
[ -f "$C" ] || die "$C not found"
[ -w "$C" ] || die "$C is not writable (EFI mounted read-only?)"
for k in Lilu AMFIAnchor AnchorInjector; do [ -d "$K/$k.kext" ] || die "$K/$k.kext missing"; done
[ "$($PB -c 'Print :CFBundleIdentifier' "$K/AnchorInjector.kext/Contents/Info.plist")" = org.theformidable.xnu-nvg.AnchorInjector ] \
  || die "AnchorInjector.kext is not the xnu-nvg anchor"
if [ $BACKUP = 1 ]; then
  [ -f "$C.antes-b2" ] && { mv "$C.antes-b2" "$C.antes-b2.$(date +%Y%m%d-%H%M%S)" || die "old backup"; }
  cp "$C" "$C.antes-b2" || die "backup"
  echo "backup: $C.antes-b2"
fi
n() { $PB -c "Print :Kernel:Add" "$C" | grep -c '^    Dict {'; }
get() { $PB -c "Print :Kernel:Add:$1:$2" "$C" 2>/dev/null; }
idx() { local i=0 c; c=$(n); while [ $i -lt $c ]; do [ "$(get $i BundlePath)" = "$1" ] && { echo $i; return; }; i=$((i+1)); done; }
del() { local i; i=$(idx "$1"); [ -n "$i" ] && { $PB -c "Delete :Kernel:Add:$i" "$C" || die "delete $1"; }; }
ins() {  # ins POS BUNDLE EXE COMMENT
  $PB -c "Add :Kernel:Add:$1 dict" -c "Add :Kernel:Add:$1:Arch string Any" -c "Add :Kernel:Add:$1:BundlePath string $2" \
      -c "Add :Kernel:Add:$1:Comment string $4" -c "Add :Kernel:Add:$1:Enabled bool true" \
      -c "Add :Kernel:Add:$1:ExecutablePath string $3" -c "Add :Kernel:Add:$1:MaxKernel string" \
      -c "Add :Kernel:Add:$1:MinKernel string" -c "Add :Kernel:Add:$1:PlistPath string Contents/Info.plist" "$C" || die "add $2"
}
L=$(idx Lilu.kext); [ -n "$L" ] || die "no Lilu.kext in Kernel > Add"
$PB -c "Set :Kernel:Add:$L:Enabled true" "$C" || die "Lilu"
del AMFIAnchor.kext; del AnchorInjector.kext
L=$(idx Lilu.kext)
ins $((L+1)) AMFIAnchor.kext Contents/MacOS/AMFIAnchor "AMFIAnchor 0.1.2 (b00t0x)"
ins $((L+2)) AnchorInjector.kext "" "xnu-nvg CA anchor (B2)"
P=$(idx AMFIPass.kext); [ -n "$P" ] && { $PB -c "Set :Kernel:Add:$P:Enabled false" "$C" || die "AMFIPass"; }
a=$($PB -c "Print :NVRAM:Add:$G:boot-args" "$C") || die "boot-args"
b=$(for t in $a; do case $t in (amfi_get_out_of_my_way=*|amfi=*) ;; (*) printf '%s ' "$t";; esac; done); b=${b% }
$PB -c "Set :NVRAM:Add:$G:boot-args $b" "$C" || die "set boot-args"
plutil -lint "$C" >/dev/null || die "config does not parse"
# read back: PlistBuddy can print an error and still return 0 (read-only volume), so check what is on disk
[ "$($PB -c "Print :NVRAM:Add:$G:boot-args" "$C")" = "$b" ] || die "boot-args not written"
L=$(idx Lilu.kext); [ "$(idx AMFIAnchor.kext)" = $((L+1)) ] && [ "$(idx AnchorInjector.kext)" = $((L+2)) ] || die "order not written"
[ -z "$P" ] || [ "$(get "$(idx AMFIPass.kext)" Enabled)" = false ] || die "AMFIPass still enabled"
echo "boot-args: $b"
echo "B2_USB PASS $C: Lilu -> AMFIAnchor -> AnchorInjector, AMFIPass off, no amfi boot-args"
