#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# K1: switch the separate OpenCore stick between its saved profile, the independent K1 profile and the F1 profile.
# Running this script edits the selected external USB volume's EFI/OC/config.plist and may copy kexts there.
# The previous config.plist is kept next to it and under the repository's build/k1/stick-backups directory.
#
#   kernel/k1/k1_usb.sh status [VOLUME]
#   kernel/k1/k1_usb.sh k1  KEXT_DIR [--display DIR [--nvgfb DIR]] [--nvga DIR] [--nmhda DIR|--hda DIR] [--applebars N] [--amfioff] [--inert|--nokext] [--without "ARGS"] [--with "ARGS"] [VOLUME]
#                                                --amfioff adds amfi_get_out_of_my_way=1; --inert injects XnuNvgRM with
#                                                xnvg=0 (gate closed); --nokext injects no NVIDIA kext (bisection);
#                                                --without "debug=0x100" leaves a K1 boot-arg out (bisection);
#                                                --with "kextlog=0xffff" adds diagnostic boot-args (this boot only)
#                                                KEXT_DIR holds XnuNvgRM.kext and SHA256SUMS (build_kext.sh's OUT_DIR);
#                                                --display adds NVGDisplay.kext (kernel/display/build_kext.sh OUT) and
#                                                --nvgfb NVGFramebuffer.kext (nvgfb/build_kext.sh target OUT), loaded in
#                                                that order after XnuNvgRM; the boot-args stay those of K1;
#                                                --nvga adds NVGAControl.kext (kernel/accel/control/build_kext.sh OUT,
#                                                checked against OUT/SHA256SUMS) last, and nvga=1 for this boot
#                                                --applebars N sets OpenCore's Booter > Quirks > ResizeAppleGpuBars
#                                                (-1: the BARs as the firmware sized them; N: at most 2^N MB). The
#                                                stick's value before the first change is restored by "uvm" (D-K31)
#                                                --nmhda DIR adds NMHDA.kext (HDMI/DP audio, Lilu plugin,
#                                                DIR holds NMHDA.kext and SHA256SUMS, from packages
#                                                built before VoodooHDA) after Lilu
#                                                and AppleALC, and disables SimpleHDA.kext unless it is Tahoe-only (MinKernel 25+,
#                                                then enabled). Disabled is remembered: "uvm", or k1
#                                                without --nmhda, enables it again). Lilu must be in Kernel > Add before
#                                                it, enabled, at a version NMHDA links against. Off for one boot:
#                                                --with -nmhdaoff (or the config.plist kept next to the new one)
#                                                --hda DIR adds VoodooHDA.kext (HDMI/DP audio on the NVIDIA function
#                                                only; kernel/audio/voodoohda/build.sh) instead of NMHDA: no Lilu, no AppleHDA
#   kernel/k1/k1_usb.sh uvm [VOLUME]              restore the saved profile after independent K1
#
# K1 profile:
#   - Kernel > Add: XnuNvgRM.kext enabled; every other NVIDIA kext the stick injects (NVRMUVMExp, NVGUVM, ...) disabled,
#     so only our kernel is offered the card;
#   - boot-args: the stick's own boot-args (as saved at the first switch) plus
#       -v keepsyms=1 debug=0x100     verbose start, symbolised panics, and a panic stays on screen instead of restarting
#       xnvg=1 xnvgcrumb=1             enables only the independent NVGRM K1 path; last step is kept in NVRAM
# The stick's OpenCore must rewrite boot-args at every start (NVRAM > Delete lists boot-args): checked, or nothing changes.
# The internal disk, its EFI partition, /Library/Extensions and the kernel collections are never touched. The way back to
# the normal boot is to start without the stick.
set -u
PATH=/usr/bin:/bin:/usr/sbin:/sbin
PB=/usr/libexec/PlistBuddy
G=7C436110-AB2A-4BBB-A880-FE41995C9F82
# NVG_K1_DIAG=0 (xnvg for users): only what the driver needs; -v, panic symbols and the NVRAM crumb are diagnostics
K1ARGS="-v keepsyms=1 debug=0x100 xnvg=1 xnvgcrumb=1"
[ "${NVG_K1_DIAG:-1}" != 0 ] || K1ARGS="xnvg=1"
LEGACY_DROP="nvfb=1 nvaccel=1 nvfbheads=4 nvfbhidpi=1 -nvoff -nmdrmoff -nvkmsnosmooth"
die() { echo "STOP: $*" >&2; exit 1; }
cmd=${1:?status, k1 or uvm}; shift
[ "$cmd" != f1 ] || die "the F1 bridge profile was removed; use independent NVGDisplay + NVGFramebuffer in K1"
KD=""; case "$cmd" in k1) KD=${1:?KEXT_DIR}; shift;; esac
DISPLAY_DIR=""; NVGFB_DIR=""; NVGA_DIR=""; NMHDA_DIR=""; HDA_DIR=""; APPLEBARS=""; AMFIOFF=0; K1MODE=run; WITHOUT=""; WITH=""
[ "$cmd" != k1 ] || APPLEBARS=${NVG_K1_APPLEBARS:-}   # xnvg: as --applebars, through tanda_final.sh
while [ $# -gt 0 ]; do
  case "$1" in
    --amfioff) AMFIOFF=1; shift;;          # Isaac 2026-12-04: amfi_get_out_of_my_way=1 amfi=0x80, this boot only
    --inert) K1MODE=inert; shift;;         # bisect: XnuNvgRM injected but its gate closed (xnvg=0)
    --nokext) K1MODE=nokext; shift;;       # bisect: the K1 boot-args with no NVIDIA kext injected at all
    --without) WITHOUT=${2:?--without "ARGS"}; shift 2;;   # bisect: these K1 boot-args left out (this boot only)
    --with) WITH=${2:?--with "ARGS"}; shift 2;;            # diagnostics: e.g. kextlog=0xffff (this boot only)
    --display) DISPLAY_DIR=${2:?--display DIR}; shift 2;;
    --nvgfb) NVGFB_DIR=${2:?--nvgfb DIR}; shift 2;;
    --nvga) NVGA_DIR=${2:?--nvga DIR}; shift 2;;   # NVGAControl (A3a): matches XnuNvgRM, only with nvga=1
    --nmhda) NMHDA_DIR=${2:?--nmhda DIR}; shift 2;;   # NMHDA: HDMI/DP audio as the reference (Lilu plugin), replaces SimpleHDA
    --hda) HDA_DIR=${2:?--hda DIR}; shift 2;;
    --applebars) APPLEBARS=${2:?--applebars N}; shift 2;;  # D-K31: Booter > Quirks > ResizeAppleGpuBars (-1 = firmware's BARs)
    *) break;;
  esac
done
[ "$cmd" = k1 ] || [ -z "$DISPLAY_DIR$NVGFB_DIR$NVGA_DIR$NMHDA_DIR$HDA_DIR$APPLEBARS" ] || { echo "STOP: --display, --nvgfb, --nvga, --nmhda, --hda and --applebars go with k1 only" >&2; exit 1; }
[ -z "$NMHDA_DIR" ] || [ -z "$HDA_DIR" ] || { echo "STOP: --nmhda or --hda, not both" >&2; exit 1; }
case "$APPLEBARS" in ""|-1|[0-9]|1[0-9]) ;; *) echo "STOP: --applebars $APPLEBARS: OpenCore takes -1 (off) or 0..19 (2^N MB)" >&2; exit 1;; esac
[ -z "$NVGFB_DIR" ] || [ -n "$DISPLAY_DIR" ] || { echo "STOP: --nvgfb needs --display (NVGFramebuffer sits on NVGDisplay)" >&2; exit 1; }
V=${1:-/Volumes/NVUVMEXP}
E=$V/EFI/OC; C=$E/config.plist; STATE=$E/xnvg-profile.txt
ROOT=$(cd "$(dirname "$0")/../.." && pwd -P)
BACKUP_ROOT=${NVG_K1_BACKUP_DIR:-$ROOT/build/k1/stick-backups}

# --- the stick: an external USB volume with OpenCore, not the disk macOS starts from ------------------------------------
[ -f "$E/OpenCore.efi" ] && [ -f "$C" ] || die "no OpenCore at $V (is the stick plugged in and mounted?)"
info=$(diskutil info "$V") || die "diskutil cannot see $V"
field() { echo "$info" | sed -n "s|^ *$1: *||p" | head -1; }
dev=$(field 'Part of Whole')   # status prints it, with or without the checks below
if [ "${NVG_K1_INTERNO:-0}" != 1 ]; then   # =1: tools/xnvg installing on the OpenCore of the startup disk, with the boot guard
[ "$(field 'Protocol')" = USB ] || die "$V is not on a USB disk"
[ "$(field 'Device Location')" = External ] || die "$V is not external"
root_disk=$(diskutil info / | sed -n 's/^ *APFS Physical Store: *//p' | sed 's/s[0-9]*$//')
[ -n "$dev" ] && [ "$dev" != "$root_disk" ] || die "$V is on the disk macOS starts from"
fi
plutil -lint "$C" >/dev/null || die "$C does not parse; not touching it"

kadd_list() { $PB -c "Print :Kernel:Add" "$C" | grep -c 'BundlePath = '; }
kadd_get() { $PB -c "Print :Kernel:Add:$1:$2" "$C" 2>/dev/null; }
show() {
  echo "stick $V ($dev)"
  echo "boot-args: $($PB -c "Print :NVRAM:Add:$G:boot-args" "$C" 2>/dev/null)"
  echo "GPU BARs: Booter ResizeAppleGpuBars=$($PB -c 'Print :Booter:Quirks:ResizeAppleGpuBars' "$C" 2>/dev/null)" \
       "UEFI ResizeGpuBars=$($PB -c 'Print :UEFI:Quirks:ResizeGpuBars' "$C" 2>/dev/null)"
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
  mkdir -p "$BACKUP_ROOT" && cp "$C" "$BACKUP_ROOT/config.plist.$stamp" \
    || die "backup in $BACKUP_ROOT failed"
  echo "backup: $C.$stamp.bak"
}

# Kernel > Add entry of a profile's kext: enable it (add it when missing); disable every other NVIDIA kext the stick injects
# and the other profile's kext. What was enabled before is remembered in the state file (disabled=), for "uvm".
OURS=" XnuNvgRM.kext NVGDisplay.kext NVGFramebuffer.kext NVGAControl.kext NMHDA.kext VoodooHDA.kext "
enable_set() {  # enable_set "BUNDLE|EXECUTABLE|COMMENT" ... : in load order (each one depends on the previous)
  local spec want="" n i=0 b last=-1 idx
  disabled=$(sed -n 's/^disabled=//p' "$STATE")
  for spec in "$@"; do want="$want ${spec%%|*} "; done
  n=$(kadd_list)
  while [ $i -lt "$n" ]; do
    b=$(kadd_get $i BundlePath)
    case "$want" in
      *" $b "*) $PB -c "Set :Kernel:Add:$i:Enabled true" "$C";;
      *) case "$OURS" in
           *" $b "*) $PB -c "Set :Kernel:Add:$i:Enabled false" "$C";;
           *) case "$b" in *NVRM*|*NVGUVM*|*NVAccel*|*NVRMFB*|*NVRMAGDC*)
                if [ "$(kadd_get $i Enabled)" = true ]; then
                  $PB -c "Set :Kernel:Add:$i:Enabled false" "$C"
                  case " $disabled " in *" $b "*) ;; *) disabled="$disabled $b";; esac
                fi;; esac;;
         esac;;
    esac
    i=$((i + 1))
  done
  for spec in "$@"; do  # add what is missing, at the end, in order; then check the order OpenCore will load
    local bundle=${spec%%|*} rest=${spec#*|}; local exe=${rest%%|*} comment=${rest#*|}
    idx=""; i=0; n=$(kadd_list)
    while [ $i -lt "$n" ]; do [ "$(kadd_get $i BundlePath)" = "$bundle" ] && idx=$i; i=$((i + 1)); done
    if [ -z "$idx" ]; then
      $PB -c "Add :Kernel:Add:$n dict" -c "Add :Kernel:Add:$n:Arch string x86_64" \
          -c "Add :Kernel:Add:$n:BundlePath string $bundle" -c "Add :Kernel:Add:$n:Comment string $comment" \
          -c "Add :Kernel:Add:$n:Enabled bool true" -c "Add :Kernel:Add:$n:ExecutablePath string $exe" \
          -c "Add :Kernel:Add:$n:MaxKernel string" -c "Add :Kernel:Add:$n:MinKernel string" \
          -c "Add :Kernel:Add:$n:PlistPath string Contents/Info.plist" "$C" || die "Kernel > Add failed"
      idx=$n
    fi
    [ "$idx" -gt "$last" ] || die "Kernel > Add has $bundle before the kext it depends on; fix the order by hand"
    last=$idx
  done
}
put_kext() {  # put_kext SRC_KEXT BUNDLE_ID : copy a checked kext to the stick
  local src=$1 id=$2 name; name=$(basename "$1")
  [ -d "$src" ] || die "$src: not found"
  [ "$($PB -c 'Print :CFBundleIdentifier' "$src/Contents/Info.plist")" = "$id" ] || die "$src is not $id"
  rm -rf "${E:?}/Kexts/$name" && cp -R "$src" "$E/Kexts/" || die "kext copy failed ($name)"
  echo "$name $(find "$E/Kexts/$name/Contents/MacOS" -type f -exec shasum -a 256 {} + | cut -c1-64)"
}
kadd_idx() { local i=0 n; n=$(kadd_list); while [ $i -lt "$n" ]; do [ "$(kadd_get $i BundlePath)" = "$1" ] && { echo $i; return; }; i=$((i + 1)); done; }
ver_ge() { [ "$(printf '%s\n%s\n' "$1" "$2" | sort -V | head -1)" = "$2" ]; }   # ver_ge HAVE WANT
nmhda_check() {  # before anything changes: Lilu in Kernel > Add, enabled, on the stick, at a version NMHDA links against
  local li lv lc want
  li=$(kadd_idx Lilu.kext); [ -n "$li" ] || die "--nmhda: no Lilu.kext in Kernel > Add (NMHDA is a Lilu plugin)"
  [ "$(kadd_get "$li" Enabled)" = true ] || die "--nmhda: Lilu.kext is in Kernel > Add but disabled"
  [ -d "$E/Kexts/Lilu.kext" ] || die "--nmhda: Kernel > Add lists Lilu.kext but $E/Kexts has none"
  want=$($PB -c 'Print :OSBundleLibraries:as.vit9696.Lilu' "$MK/Contents/Info.plist" 2>/dev/null) || die "NMHDA declares no Lilu dependency"
  lv=$($PB -c 'Print :CFBundleVersion' "$E/Kexts/Lilu.kext/Contents/Info.plist" 2>/dev/null)
  lc=$($PB -c 'Print :OSBundleCompatibleVersion' "$E/Kexts/Lilu.kext/Contents/Info.plist" 2>/dev/null)
  ver_ge "$lv" "$want" && ver_ge "$want" "${lc:-0}" || die "--nmhda: NMHDA needs Lilu $want; the stick has $lv (compatible from ${lc:-?})"
  echo "NMHDA: Lilu $lv on the stick (NMHDA asks $want)"
}
nmhda_set() {  # NMHDA enabled after Lilu and AppleALC. SimpleHDA: a Tahoe-only entry (MinKernel 25+) goes on, since
  # macOS 26 ships no AppleHDA and SimpleHDA brings back the AppleHDAController NMHDA patches; any other is turned
  # off and remembered in disabled= (restored by uvm)
  local li ai mi sh n
  li=$(kadd_idx Lilu.kext); ai=$(kadd_idx AppleALC.kext); mi=$(kadd_idx NMHDA.kext)
  if [ -z "$mi" ]; then
    n=$(kadd_list)
    $PB -c "Add :Kernel:Add:$n dict" -c "Add :Kernel:Add:$n:Arch string x86_64" \
        -c "Add :Kernel:Add:$n:BundlePath string NMHDA.kext" -c "Add :Kernel:Add:$n:Comment string K1: NMHDA, HDMI/DP audio (Lilu plugin, GPL-3.0)" \
        -c "Add :Kernel:Add:$n:Enabled bool true" -c "Add :Kernel:Add:$n:ExecutablePath string Contents/MacOS/NMHDA" \
        -c "Add :Kernel:Add:$n:MaxKernel string" -c "Add :Kernel:Add:$n:MinKernel string" \
        -c "Add :Kernel:Add:$n:PlistPath string Contents/Info.plist" "$C" || die "Kernel > Add failed (NMHDA)"
    mi=$n
  fi
  [ "$mi" -gt "$li" ] || die "Kernel > Add has NMHDA.kext before Lilu.kext; fix the order by hand"
  [ -z "$ai" ] || [ "$mi" -gt "$ai" ] || die "Kernel > Add has NMHDA.kext before AppleALC.kext; fix the order by hand"
  $PB -c "Set :Kernel:Add:$mi:Enabled true" "$C"
  sh=$(kadd_idx SimpleHDA.kext)
  [ -n "$sh" ] || return 0
  case "$(kadd_get "$sh" MinKernel)" in
    2[5-9].*) $PB -c "Set :Kernel:Add:$sh:Enabled true" "$C"; disabled=$(echo " $disabled " | sed 's/ SimpleHDA.kext / /g') ;;
    *) if [ "$(kadd_get "$sh" Enabled)" = true ]; then
         $PB -c "Set :Kernel:Add:$sh:Enabled false" "$C"
         case " $disabled " in *" SimpleHDA.kext "*) ;; *) disabled="$disabled SimpleHDA.kext";; esac
       fi ;;
  esac
}
nmhda_unset() {  # k1 without --nmhda: NMHDA is already off (enable_set); SimpleHDA back on if we turned it off
  local sh; case " $disabled " in *" SimpleHDA.kext "*) ;; *) return;; esac
  sh=$(kadd_idx SimpleHDA.kext); [ -z "$sh" ] || $PB -c "Set :Kernel:Add:$sh:Enabled true" "$C"
  disabled=$(echo " $disabled " | sed 's/ SimpleHDA.kext / /g')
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
  { echo "profile=$1"; grep '^saved=\|^boot-args=\|^applebars=' "$STATE"; echo "disabled=$(echo $disabled)"; } > "$STATE.tmp"
  mv -f "$STATE.tmp" "$STATE"
}

case "$cmd" in
k1)
  (cd "$KD" && shasum -a 256 -c SHA256SUMS >/dev/null) || die "$KD: XnuNvgRM.kext does not match its SHA256SUMS"
  [ "$($PB -c 'Print :CFBundleIdentifier' "$KD/XnuNvgRM.kext/Contents/Info.plist")" = com.theformidable.xnu-nvg.NVGRM ] \
    || die "$KD/XnuNvgRM.kext is not NVGRM"
  RM_VERSION=$($PB -c 'Print :CFBundleVersion' "$KD/XnuNvgRM.kext/Contents/Info.plist" 2>/dev/null) || die "RM bundle has no CFBundleVersion"
  case "$RM_VERSION" in 620.70.06|620.85.02) ;; *) die "unsupported RM bundle version: $RM_VERSION";; esac
  set -- "XnuNvgRM.kext|Contents/MacOS/XnuNvgRM|K1: NVGRM (xnu-nvg)"
  [ "$K1MODE" = nokext ] && set --
  if [ -n "$DISPLAY_DIR" ]; then
    DK=$DISPLAY_DIR/NVGDisplay.kext; [ -d "$DK" ] || die "$DISPLAY_DIR: no NVGDisplay.kext (kernel/display/build_kext.sh)"
    [ "$($PB -c 'Print :CFBundleIdentifier' "$DK/Contents/Info.plist" 2>/dev/null)" = com.theformidable.xnu-nvg.NVGDisplay ] || die "$DK is not NVGDisplay"
    DISPLAY_VERSION=$($PB -c 'Print :CFBundleVersion' "$DK/Contents/Info.plist" 2>/dev/null) || die "NVGDisplay bundle has no CFBundleVersion"
    DISPLAY_DEP_VERSION=$($PB -c "Print :OSBundleLibraries:com.theformidable.xnu-nvg.NVGRM" "$DK/Contents/Info.plist" 2>/dev/null) || die "NVGDisplay has no NVGRM dependency version"
    [ "$DISPLAY_VERSION" = "$RM_VERSION" ] && [ "$DISPLAY_DEP_VERSION" = "$RM_VERSION" ] || die "NVGDisplay ($DISPLAY_VERSION, RM dependency $DISPLAY_DEP_VERSION) does not match NVGRM $RM_VERSION; rebuild both from one OGKM tree"
    set -- "$@" "NVGDisplay.kext|Contents/MacOS/NVGDisplay|K1: NVGDisplay, NVKMS (xnu-nvg)"
  fi
  if [ -n "$NVGFB_DIR" ]; then
    NK=$NVGFB_DIR/NVGFramebuffer.kext; [ -d "$NK" ] || NK=$NVGFB_DIR/target/NVGFramebuffer.kext
    [ -d "$NK" ] || die "$NVGFB_DIR: no NVGFramebuffer.kext (kernel/nvgfb/build_kext.sh target ... OUT)"
    FB_VERSION=$($PB -c 'Print :NVGNvidiaDriverVersion' "$NK/Contents/Info.plist" 2>/dev/null) || die "NVGFramebuffer has no NVIDIA driver version marker"
    [ "$FB_VERSION" = "$RM_VERSION" ] || die "NVGFramebuffer was built for NVIDIA $FB_VERSION, but NVGRM is $RM_VERSION"
    set -- "$@" "NVGFramebuffer.kext|Contents/MacOS/NVGFramebuffer|K1: NVGFramebuffer on NVGDisplay (xnu-nvg)"
  fi
  if [ -n "$NVGA_DIR" ]; then
    [ "$K1MODE" = run ] || die "--nvga needs the GPU claimed (not with --inert or --nokext)"
    AK=$NVGA_DIR/NVGAControl.kext; [ -d "$AK" ] || die "$NVGA_DIR: no NVGAControl.kext (kernel/accel/control/build_kext.sh)"
    (cd "$NVGA_DIR" && shasum -a 256 -c SHA256SUMS >/dev/null) || die "$NVGA_DIR: NVGAControl does not match its SHA256SUMS"
    NVGA_VERSION=$($PB -c 'Print :NVGNvidiaDriverVersion' "$AK/Contents/Info.plist" 2>/dev/null) || die "NVGAControl has no NVIDIA driver version marker"
    [ "$NVGA_VERSION" = "$RM_VERSION" ] || die "NVGAControl was built for NVIDIA $NVGA_VERSION, but NVGRM is $RM_VERSION"
    set -- "$@" "NVGAControl.kext|Contents/MacOS/NVGAControl|K1: NVGAControl, NVGA RM side on XnuNvgRM (xnu-nvg)"
  fi
  if [ -n "$NMHDA_DIR" ]; then
    MK=$NMHDA_DIR/NMHDA.kext; [ -d "$MK" ] || die "$NMHDA_DIR: no NMHDA.kext (only packages built before VoodooHDA carry it)"
    (cd "$NMHDA_DIR" && shasum -a 256 -c SHA256SUMS >/dev/null) || die "$NMHDA_DIR: NMHDA does not match its SHA256SUMS"
    nmhda_check
  fi
  if [ -n "$HDA_DIR" ]; then
    HK=$HDA_DIR/VoodooHDA.kext; [ -d "$HK" ] || die "$HDA_DIR: no VoodooHDA.kext (kernel/audio/voodoohda/build.sh)"
    (cd "$HDA_DIR" && shasum -a 256 -c SHA256SUMS >/dev/null) || die "$HDA_DIR: VoodooHDA does not match its SHA256SUMS"
    set -- "$@" "VoodooHDA.kext|Contents/MacOS/VoodooHDA_BL|K1: VoodooHDA, NVIDIA HDMI/DP audio (BSD-2-Clause)"
  fi
  for t in $WITHOUT; do   # every boot-arg is checked before the config.plist is touched: a STOP leaves it as it was
    case " $K1ARGS " in *" $t "*) ;; *) die "--without $t: not a K1 boot-arg ($K1ARGS)";; esac
    case "$t" in xnvg=1) [ "$K1MODE" = run ] && die "--without xnvg=1: use --inert";; esac
  done
  for t in $WITH; do
    case "$t" in
      xnvgflr=1) ;;   # D-K25: reset the GPU function after a failed GPU start (K1 only; the gate stays the profile's)
      xnvgbar1=0x[0-9a-fA-F]*) ;;   # D-K32: resize BAR1 and place it at this address before the RM starts
      xnvgcons=[012]|xnvgdevmem=0|xnvgrmcons=0) ;;   # bisection after the 7th/8th boots: D-K36 mode, D-K35 off, D-K37
      xnvgpm=[01]) ;;   # sleep/resume with VRAM kept: on by default since 14-dic (validated K1 13-dic), =0 turns it off
      xnvg*) die "--with $t: the independent K1 gate's boot-args are set by the profile";;
      nvga=*) die "--with $t: use --nvga DIR (it injects NVGAControl too)";;
      -nmhdaoff) [ -n "$NMHDA_DIR" ] || die "--with -nmhdaoff: only with --nmhda";;
    esac
    case "$t" in -[a-zA-Z]*|[a-zA-Z]*=*) ;; *) die "--with $t: not a boot-arg";; esac
  done
  backup; first_switch
  put_kext "$KD/XnuNvgRM.kext" com.theformidable.xnu-nvg.NVGRM
  [ -z "$DISPLAY_DIR" ] || put_kext "$DK" com.theformidable.xnu-nvg.NVGDisplay
  [ -z "$NVGFB_DIR" ] || put_kext "$NK" com.theformidable.xnu-nvg.NVGFramebuffer
  [ -z "$NVGA_DIR" ] || put_kext "$AK" com.theformidable.xnu-nvg.NVGAControl
  [ -z "$NMHDA_DIR" ] || put_kext "$MK" com.nullmoth.NMHDA
  [ -z "$HDA_DIR" ] || put_kext "$HK" org.voodoo.driver.VoodooHDA
  enable_set "$@"
  if [ -n "$NMHDA_DIR" ]; then nmhda_set; else nmhda_unset; fi
  args=$K1ARGS; name=k1
  [ "$K1MODE" = inert ] && { args=$(echo "$args" | sed 's/xnvg=1/xnvg=0/'); name=k1-inert; }
  [ "$K1MODE" = nokext ] && name=k1-nokext
  for t in $WITHOUT; do
    args=$(echo " $args " | sed "s/ $t / /g; s/^ //; s/ $//"); name="$name-no$(echo "$t" | sed 's/^-//; s/=.*//')"
  done
  [ "$AMFIOFF" = 1 ] && { args="$args amfi_get_out_of_my_way=1 amfi=0x80"; name="$name-amfioff"; }
  [ -n "$NVGA_DIR" ] && { args="$args nvga=1"; name="$name-nvga"; }
  for t in $WITH; do
    args="$args $t"; name="$name-with$(echo "$t" | sed 's/^-//; s/=.*//')"
  done
  if [ -n "$APPLEBARS" ]; then  # D-K31: the K1 boot sees BAR1 as OpenCore leaves it; the UVM value is kept for "uvm"
    grep -q '^applebars=' "$STATE" \
      || echo "applebars=$($PB -c 'Print :Booter:Quirks:ResizeAppleGpuBars' "$C" 2>/dev/null || echo none)" >> "$STATE"
    $PB -c "Set :Booter:Quirks:ResizeAppleGpuBars $APPLEBARS" "$C" 2>/dev/null \
      || $PB -c "Add :Booter:Quirks:ResizeAppleGpuBars integer $APPLEBARS" "$C" || die "ResizeAppleGpuBars"
    name="$name-bars$APPLEBARS"
  fi
  set_profile "$name" "$(profile_args "$LEGACY_DROP xnvg=0 xnvg=1 nvga=1 amfi_get_out_of_my_way=1 amfi=0x80 $WITH" "$args")"
  ;;
uvm)
  [ -f "$STATE" ] || die "the stick was never switched to independent K1"
  backup
  args=$(sed -n 's/^boot-args=//p' "$STATE"); disabled=$(sed -n 's/^disabled=//p' "$STATE")
  n=$(kadd_list); i=0
  while [ $i -lt "$n" ]; do
    b=$(kadd_get $i BundlePath)
    case "$OURS" in *" $b "*) $PB -c "Set :Kernel:Add:$i:Enabled false" "$C";; esac
    case " $disabled " in *" $b "*) $PB -c "Set :Kernel:Add:$i:Enabled true" "$C";; esac
    i=$((i + 1))
  done
  disabled=""
  ab=$(sed -n 's/^applebars=//p' "$STATE")
  case "$ab" in
    "") ;;
    none) $PB -c "Delete :Booter:Quirks:ResizeAppleGpuBars" "$C";;
    *) $PB -c "Set :Booter:Quirks:ResizeAppleGpuBars $ab" "$C";;
  esac
  sed -i '' '/^applebars=/d' "$STATE"
  set_profile uvm "$args"
  ;;
*) die "unknown command $cmd";;
esac
plutil -lint "$C" || die "the new config.plist does not parse: put the backup back"
sync
show
