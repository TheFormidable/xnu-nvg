#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# K1: switch the separate OpenCore stick (the UVM test stick, volume NVUVMEXP) between its UVM profile, the K1
# profile and the F1 profile, without erasing it: only EFI/OC/config.plist and the profile's kext in EFI/OC/Kexts change, and the previous
# config.plist is kept next to it (config.plist.<date>.bak) and in ~/nullmoth-claude/k1/stick-backups/.
#
#   kernel/k1/k1_usb.sh status [VOLUME]
#   kernel/k1/k1_usb.sh k1  KEXT_DIR [VOLUME]     KEXT_DIR holds XnuNvgRM.kext and SHA256SUMS (build_kext.sh's OUT_DIR)
#   kernel/k1/k1_usb.sh f1  KEXT_DIR [VOLUME]     KEXT_DIR holds NVGFramebufferBridge.kext (kernel/nvgfb/build_kext.sh
#                                                bridge ... OUT: OUT or OUT/bridge)
#   kernel/k1/k1_usb.sh uvm [VOLUME]              back to the stick as it was before the first switch to K1 or F1
#
# F1 profile (NVGFramebuffer, kernel/nvgfb/docs/NVGFB-00-diseno.md §6): NVGFramebufferBridge.kext enabled, every other
# NVIDIA kext the stick injects and XnuNvgRM disabled (the fork's NVRM from /Library/Extensions drives the card);
# boot-args: the saved ones without nvfb=1 nvaccel=1 nvfbheads=4 nvfbhidpi=1, plus -v keepsyms=1 nvgfb=1. No -nvoff.
#
# K1 profile:
#   - Kernel > Add: XnuNvgRM.kext enabled; every other NVIDIA kext the stick injects (NVRMUVMExp, NVGUVM, ...) disabled,
#     so only our kernel is offered the card;
#   - boot-args: the stick's own boot-args (as saved at the first switch) plus
#       -v keepsyms=1 debug=0x100     verbose start, symbolised panics, and a panic stays on screen instead of restarting
#       -nvoff -nmdrmoff               the fork's NVRM, NVRMFB, NVAccel, NVRMAGDC and NMDRM leave the card alone
#       xnvg=1 xnvgcrumb=1             NVGRM claims the card (it refuses without -nvoff); last step kept in NVRAM
# The stick's OpenCore must rewrite boot-args at every start (NVRAM > Delete lists boot-args): checked, or nothing changes.
# The internal disk, its EFI partition, /Library/Extensions and the kernel collections are never touched. The way back to
# the normal boot is to start without the stick.
set -u
PATH=/usr/bin:/bin:/usr/sbin:/sbin
PB=/usr/libexec/PlistBuddy
G=7C436110-AB2A-4BBB-A880-FE41995C9F82
K1ARGS="-v keepsyms=1 debug=0x100 -nvoff -nmdrmoff xnvg=1 xnvgcrumb=1"
# F1 (kernel/nvgfb/docs/NVGFB-00-diseno.md §6): the fork's NVRMFB and NVAccel stay loaded but do not start without
# their boot-args; the bridge takes NVRMDisplay's nub 0. F1DROP is never kept in the K1 or F1 profile.
F1DROP="nvfb=1 nvaccel=1 nvfbheads=4 nvfbhidpi=1"
F1ARGS="-v keepsyms=1 nvgfb=1"
die() { echo "STOP: $*" >&2; exit 1; }
cmd=${1:?status, k1, f1 or uvm}; shift
KD=""; case "$cmd" in k1|f1) KD=${1:?KEXT_DIR}; shift;; esac
V=${1:-/Volumes/NVUVMEXP}
E=$V/EFI/OC; C=$E/config.plist; STATE=$E/xnvg-profile.txt

# --- the stick: an external USB volume with OpenCore, not the disk macOS starts from ------------------------------------
[ -f "$E/OpenCore.efi" ] && [ -f "$C" ] || die "no OpenCore at $V (is the stick plugged in and mounted?)"
info=$(diskutil info "$V") || die "diskutil cannot see $V"
field() { echo "$info" | sed -n "s|^ *$1: *||p" | head -1; }
[ "$(field 'Protocol')" = USB ] || die "$V is not on a USB disk"
[ "$(field 'Device Location')" = External ] || die "$V is not external"
dev=$(field 'Part of Whole')
root_disk=$(diskutil info / | sed -n 's/^ *APFS Physical Store: *//p' | sed 's/s[0-9]*$//')
[ -n "$dev" ] && [ "$dev" != "$root_disk" ] || die "$V is on the disk macOS starts from"
plutil -lint "$C" >/dev/null || die "$C does not parse; not touching it"

kadd_list() { $PB -c "Print :Kernel:Add" "$C" | grep -c 'BundlePath = '; }
kadd_get() { $PB -c "Print :Kernel:Add:$1:$2" "$C" 2>/dev/null; }
show() {
  echo "stick $V ($dev)"
  echo "boot-args: $($PB -c "Print :NVRAM:Add:$G:boot-args" "$C" 2>/dev/null)"
  n=$(kadd_list); i=0
  while [ $i -lt "$n" ]; do echo "  Kernel > Add $i: $(kadd_get $i BundlePath) enabled=$(kadd_get $i Enabled)"; i=$((i + 1)); done
  [ -f "$STATE" ] && echo "profile: $(sed -n 's/^profile=//p' "$STATE") (UVM boot-args saved $(sed -n 's/^saved=//p' "$STATE"))" \
    || echo "profile: as built (no K1 or F1 switch yet)"
}
[ "$cmd" = status ] && { show; exit 0; }
$PB -c "Print :NVRAM:Delete:$G" "$C" 2>/dev/null | grep -q 'boot-args' \
  || die "this OpenCore does not rewrite boot-args at each start (NVRAM > Delete); K1 boot-args would stay in NVRAM"

backup() {
  local stamp; stamp=$(date +%Y%m%d-%H%M%S)
  cp "$C" "$C.$stamp.bak" || die "backup on the stick failed"
  mkdir -p "$HOME/nullmoth-claude/k1/stick-backups" && cp "$C" "$HOME/nullmoth-claude/k1/stick-backups/config.plist.$stamp" \
    || die "backup in ~/nullmoth-claude/k1/stick-backups failed"
  echo "backup: $C.$stamp.bak"
}

# Kernel > Add entry of a profile's kext: enable it (add it when missing); disable every other NVIDIA kext the stick injects
# and the other profile's kext. What was enabled before is remembered in the state file (disabled=), for "uvm".
enable_only() {  # enable_only BUNDLE EXECUTABLE COMMENT
  local want=$1 exe=$2 comment=$3 n i=0 found="" b
  disabled=$(sed -n 's/^disabled=//p' "$STATE")
  n=$(kadd_list)
  while [ $i -lt "$n" ]; do
    b=$(kadd_get $i BundlePath)
    if [ "$b" = "$want" ]; then found=$i; $PB -c "Set :Kernel:Add:$i:Enabled true" "$C"
    else case "$b" in
      XnuNvgRM.kext|NVGFramebufferBridge.kext) $PB -c "Set :Kernel:Add:$i:Enabled false" "$C";;
      *NVRM*|*NVGUVM*|*NVAccel*|*NVRMFB*|*NVRMAGDC*)
        if [ "$(kadd_get $i Enabled)" = true ]; then
          $PB -c "Set :Kernel:Add:$i:Enabled false" "$C"; case " $disabled " in *" $b "*) ;; *) disabled="$disabled $b";; esac
        fi;;
    esac; fi
    i=$((i + 1))
  done
  if [ -z "$found" ]; then
    $PB -c "Add :Kernel:Add:$n dict" -c "Add :Kernel:Add:$n:Arch string x86_64" \
        -c "Add :Kernel:Add:$n:BundlePath string $want" -c "Add :Kernel:Add:$n:Comment string $comment" \
        -c "Add :Kernel:Add:$n:Enabled bool true" -c "Add :Kernel:Add:$n:ExecutablePath string $exe" \
        -c "Add :Kernel:Add:$n:MaxKernel string" -c "Add :Kernel:Add:$n:MinKernel string" \
        -c "Add :Kernel:Add:$n:PlistPath string Contents/Info.plist" "$C" || die "Kernel > Add failed"
  fi
}
first_switch() {  # remember the UVM profile's boot-args exactly, once
  [ -f "$STATE" ] && return
  { echo "profile=uvm"; echo "saved=$(date -u +%FT%TZ)"; echo "boot-args=$($PB -c "Print :NVRAM:Add:$G:boot-args" "$C")"
    echo "disabled="; } > "$STATE"
}
profile_args() {  # profile_args "REMOVE..." "ADD..." : the saved UVM boot-args without REMOVE and the ADD tokens, plus ADD
  local base t
  base=$(sed -n 's/^boot-args=//p' "$STATE")
  for t in $1 $2; do base=$(echo " $base " | sed "s/ $t / /g"); done
  echo "$base $2" | tr -s ' ' | sed 's/^ //; s/ $//'
}
set_profile() {  # set_profile NAME ARGS
  $PB -c "Set :NVRAM:Add:$G:boot-args $2" "$C" || die "boot-args"
  { echo "profile=$1"; grep '^saved=\|^boot-args=' "$STATE"; echo "disabled=$(echo $disabled)"; } > "$STATE.tmp"
  mv -f "$STATE.tmp" "$STATE"
}

case "$cmd" in
k1)
  (cd "$KD" && shasum -a 256 -c SHA256SUMS >/dev/null) || die "$KD: XnuNvgRM.kext does not match its SHA256SUMS"
  [ "$($PB -c 'Print :CFBundleIdentifier' "$KD/XnuNvgRM.kext/Contents/Info.plist")" = com.theformidable.xnu-nvg.NVGRM ] \
    || die "$KD/XnuNvgRM.kext is not NVGRM"
  backup; first_switch
  rm -rf "$E/Kexts/XnuNvgRM.kext" && cp -R "$KD/XnuNvgRM.kext" "$E/Kexts/" || die "kext copy failed"
  enable_only XnuNvgRM.kext Contents/MacOS/XnuNvgRM "K1: NVGRM (xnu-nvg)"
  set_profile k1 "$(profile_args "$F1DROP" "$K1ARGS")"
  ;;
f1)
  FK=$KD/NVGFramebufferBridge.kext; [ -d "$FK" ] || FK=$KD/bridge/NVGFramebufferBridge.kext
  [ -d "$FK" ] || die "$KD: no NVGFramebufferBridge.kext (kernel/nvgfb/build_kext.sh bridge ... OUT; give OUT)"
  [ "$($PB -c 'Print :CFBundleIdentifier' "$FK/Contents/Info.plist")" = com.theformidable.xnu-nvg.NVGFramebufferBridge ] \
    || die "$FK is not the NVGFramebuffer bridge"
  backup; first_switch
  rm -rf "$E/Kexts/NVGFramebufferBridge.kext" && cp -R "$FK" "$E/Kexts/" || die "kext copy failed"
  echo "f1 kext sha256 $(shasum -a 256 "$E/Kexts/NVGFramebufferBridge.kext/Contents/MacOS/NVGFramebuffer" | cut -c1-64)"
  enable_only NVGFramebufferBridge.kext Contents/MacOS/NVGFramebuffer "F1: NVGFramebuffer bridge (xnu-nvg)"
  set_profile f1 "$(profile_args "$F1DROP $K1ARGS" "$F1ARGS")"
  ;;
uvm)
  [ -f "$STATE" ] || die "the stick was never switched to K1 or F1"
  backup
  args=$(sed -n 's/^boot-args=//p' "$STATE"); disabled=$(sed -n 's/^disabled=//p' "$STATE")
  n=$(kadd_list); i=0
  while [ $i -lt "$n" ]; do
    b=$(kadd_get $i BundlePath)
    case "$b" in XnuNvgRM.kext|NVGFramebufferBridge.kext) $PB -c "Set :Kernel:Add:$i:Enabled false" "$C";; esac
    case " $disabled " in *" $b "*) $PB -c "Set :Kernel:Add:$i:Enabled true" "$C";; esac
    i=$((i + 1))
  done
  disabled=""
  set_profile uvm "$args"
  ;;
*) die "unknown command $cmd";;
esac
plutil -lint "$C" || die "the new config.plist does not parse: put the backup back"
sync
show
