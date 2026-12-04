#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# K1: switch the separate OpenCore stick (the UVM test stick, volume NVUVMEXP) between its UVM profile, the K1
# profile and the F1 profile, without erasing it: only EFI/OC/config.plist and the profile's kext in EFI/OC/Kexts change, and the previous
# config.plist is kept next to it (config.plist.<date>.bak) and in ~/nullmoth-claude/k1/stick-backups/.
#
#   kernel/k1/k1_usb.sh status [VOLUME]
#   kernel/k1/k1_usb.sh k1  KEXT_DIR [--display DIR [--nvgfb DIR]] [--nvga DIR] [--applebars N] [--amfioff] [--inert|--nokext] [--without "ARGS"] [--with "ARGS"] [VOLUME]
#                                                --amfioff adds amfi_get_out_of_my_way=1; --inert injects XnuNvgRM with
#                                                xnvg=0 (gate closed); --nokext injects no NVIDIA kext (bisection);
#                                                --without "-nmdrmoff debug=0x100" leaves those K1 boot-args out (bisection);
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
#   kernel/k1/k1_usb.sh f1  KEXT_DIR [VOLUME]     KEXT_DIR holds NVGFramebufferBridge.kext (kernel/nvgfb/build_kext.sh
#                                                bridge ... OUT: OUT or OUT/bridge)
#   kernel/k1/k1_usb.sh f1  --aux [VOLUME]          F1b: the bridge is in the auxKC (/Library/Extensions); the stick injects
#                                                no NVIDIA kext, only the F1 boot-args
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
F1ARGS="-v keepsyms=1 nvgfb=1 nvgfbpattern=1"   # nvgfbpattern=1: NVGFB paints colour bars when it lights a head
die() { echo "STOP: $*" >&2; exit 1; }
cmd=${1:?status, k1, f1 or uvm}; shift
KD=""; case "$cmd" in k1|f1) KD=${1:?KEXT_DIR}; shift;; esac
DISPLAY_DIR=""; NVGFB_DIR=""; NVGA_DIR=""; APPLEBARS=""; AMFIOFF=0; K1MODE=run; WITHOUT=""; WITH=""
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
    --applebars) APPLEBARS=${2:?--applebars N}; shift 2;;  # D-K31: Booter > Quirks > ResizeAppleGpuBars (-1 = firmware's BARs)
    *) break;;
  esac
done
[ "$cmd" = k1 ] || [ -z "$DISPLAY_DIR$NVGFB_DIR$NVGA_DIR$APPLEBARS" ] || { echo "STOP: --display, --nvgfb, --nvga and --applebars go with k1 only" >&2; exit 1; }
case "$APPLEBARS" in ""|-1|[0-9]|1[0-9]) ;; *) echo "STOP: --applebars $APPLEBARS: OpenCore takes -1 (off) or 0..19 (2^N MB)" >&2; exit 1;; esac
[ -z "$NVGFB_DIR" ] || [ -n "$DISPLAY_DIR" ] || { echo "STOP: --nvgfb needs --display (NVGFramebuffer sits on NVGDisplay)" >&2; exit 1; }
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
  mkdir -p "$HOME/nullmoth-claude/k1/stick-backups" && cp "$C" "$HOME/nullmoth-claude/k1/stick-backups/config.plist.$stamp" \
    || die "backup in ~/nullmoth-claude/k1/stick-backups failed"
  echo "backup: $C.$stamp.bak"
}

# Kernel > Add entry of a profile's kext: enable it (add it when missing); disable every other NVIDIA kext the stick injects
# and the other profile's kext. What was enabled before is remembered in the state file (disabled=), for "uvm".
OURS=" XnuNvgRM.kext NVGDisplay.kext NVGFramebuffer.kext NVGFramebufferBridge.kext NVGAControl.kext "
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
# D-K33: the sixth K1 boot's panic report shows the kernel's boot-args cut at 255 bytes ("... xnvgbar1=0"): the
# BAR1 address and every NVGFB boot-arg after it were lost. K1 leaves out the UVM profile's tokens that only the
# fork's NVKMS and the UVM kext read (neither loads in K1), and refuses boot-args that would not fit.
BOOTARGS_MAX=255
k1_drop() {  # the saved UVM tokens K1 has no use for: the fork NVKMS's -nvkmsnosmooth and nvguvm.* (UVM kext)
  local t out=-nvkmsnosmooth
  for t in $(sed -n 's/^boot-args=//p' "$STATE"); do case "$t" in nvguvm.*) out="$out $t";; esac; done
  echo "$out"
}
fits() {  # fits ARGS: die when the boot-args are longer than the kernel keeps
  [ ${#1} -le $BOOTARGS_MAX ] || die "boot-args are ${#1} bytes, the kernel keeps $BOOTARGS_MAX (D-K33); drop some --with: $1"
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
  set -- "XnuNvgRM.kext|Contents/MacOS/XnuNvgRM|K1: NVGRM (xnu-nvg)"
  [ "$K1MODE" = nokext ] && set --
  if [ -n "$DISPLAY_DIR" ]; then
    DK=$DISPLAY_DIR/NVGDisplay.kext; [ -d "$DK" ] || die "$DISPLAY_DIR: no NVGDisplay.kext (kernel/display/build_kext.sh)"
    set -- "$@" "NVGDisplay.kext|Contents/MacOS/NVGDisplay|K1: NVGDisplay, NVKMS (xnu-nvg)"
  fi
  if [ -n "$NVGFB_DIR" ]; then
    NK=$NVGFB_DIR/NVGFramebuffer.kext; [ -d "$NK" ] || NK=$NVGFB_DIR/target/NVGFramebuffer.kext
    [ -d "$NK" ] || die "$NVGFB_DIR: no NVGFramebuffer.kext (kernel/nvgfb/build_kext.sh target ... OUT)"
    set -- "$@" "NVGFramebuffer.kext|Contents/MacOS/NVGFramebuffer|K1: NVGFramebuffer on NVGDisplay (xnu-nvg)"
  fi
  if [ -n "$NVGA_DIR" ]; then
    [ "$K1MODE" = run ] || die "--nvga needs the GPU claimed (not with --inert or --nokext)"
    AK=$NVGA_DIR/NVGAControl.kext; [ -d "$AK" ] || die "$NVGA_DIR: no NVGAControl.kext (kernel/accel/control/build_kext.sh)"
    (cd "$NVGA_DIR" && shasum -a 256 -c SHA256SUMS >/dev/null) || die "$NVGA_DIR: NVGAControl does not match its SHA256SUMS"
    set -- "$@" "NVGAControl.kext|Contents/MacOS/NVGAControl|K1: NVGAControl, NVGA RM side on XnuNvgRM (xnu-nvg)"
  fi
  backup; first_switch
  put_kext "$KD/XnuNvgRM.kext" com.theformidable.xnu-nvg.NVGRM
  [ -z "$DISPLAY_DIR" ] || put_kext "$DK" com.theformidable.xnu-nvg.NVGDisplay
  [ -z "$NVGFB_DIR" ] || put_kext "$NK" com.theformidable.xnu-nvg.NVGFramebuffer
  [ -z "$NVGA_DIR" ] || put_kext "$AK" com.theformidable.xnu-nvg.NVGAControl
  enable_set "$@"
  args=$K1ARGS; name=k1
  [ "$K1MODE" = inert ] && { args=$(echo "$args" | sed 's/xnvg=1/xnvg=0/'); name=k1-inert; }
  [ "$K1MODE" = nokext ] && name=k1-nokext
  for t in $WITHOUT; do
    case " $K1ARGS " in *" $t "*) ;; *) die "--without $t: not a K1 boot-arg ($K1ARGS)";; esac
    case "$t" in xnvg=1) [ "$K1MODE" = run ] && die "--without xnvg=1: use --inert";; esac
    args=$(echo " $args " | sed "s/ $t / /g; s/^ //; s/ $//"); name="$name-no$(echo "$t" | sed 's/^-//; s/=.*//')"
  done
  [ "$AMFIOFF" = 1 ] && { args="$args amfi_get_out_of_my_way=1 amfi=0x80"; name="$name-amfioff"; }
  [ -n "$NVGA_DIR" ] && { args="$args nvga=1"; name="$name-nvga"; }
  for t in $WITH; do
    case "$t" in
      xnvgflr=1) ;;   # D-K25: reset the GPU function after a failed GPU start (K1 only; the gate stays the profile's)
      xnvgbar1=0x[0-9a-fA-F]*) ;;   # D-K32: resize BAR1 and place it at this address before the RM starts
      xnvg*|-nvoff|-nmdrmoff) die "--with $t: the gate's boot-args are set by the profile";;
      nvga=*) die "--with $t: use --nvga DIR (it injects NVGAControl too)";;
    esac
    case "$t" in -[a-zA-Z]*|[a-zA-Z]*=*) ;; *) die "--with $t: not a boot-arg";; esac
    args="$args $t"; name="$name-with$(echo "$t" | sed 's/^-//; s/=.*//')"
  done
  if [ -n "$APPLEBARS" ]; then  # D-K31: the K1 boot sees BAR1 as OpenCore leaves it; the UVM value is kept for "uvm"
    grep -q '^applebars=' "$STATE" \
      || echo "applebars=$($PB -c 'Print :Booter:Quirks:ResizeAppleGpuBars' "$C" 2>/dev/null || echo none)" >> "$STATE"
    $PB -c "Set :Booter:Quirks:ResizeAppleGpuBars $APPLEBARS" "$C" 2>/dev/null \
      || $PB -c "Add :Booter:Quirks:ResizeAppleGpuBars integer $APPLEBARS" "$C" || die "ResizeAppleGpuBars"
    name="$name-bars$APPLEBARS"
  fi
  final=$(profile_args "$F1DROP $(k1_drop) xnvg=0 xnvg=1 nvga=1 amfi_get_out_of_my_way=1 amfi=0x80 $WITH" "$args")
  fits "$final"
  set_profile "$name" "$final"
  ;;
f1)
  if [ "$KD" = --aux ]; then
    # F1b: the bridge links IOGraphicsFamily, which is not in the BootKC, so OpenCore cannot inject it ("Prelinked
    # injection ... Invalid Parameter", 2026-12-04). It is installed in the auxKC instead (kernel/nvgfb/mac/aux_bridge.sh,
    # sudo, by Isaac); the stick then injects no NVIDIA kext and only sets the F1 boot-args.
    [ -d /Library/Extensions/NVGFramebufferBridge.kext ] \
      || die "F1b: /Library/Extensions/NVGFramebufferBridge.kext is not installed (sudo kernel/nvgfb/mac/aux_bridge.sh install ...)"
    backup; first_switch
    enable_set
    set_profile f1b "$(profile_args "$F1DROP $K1ARGS" "$F1ARGS")"
  else
  FK=$KD/NVGFramebufferBridge.kext; [ -d "$FK" ] || FK=$KD/bridge/NVGFramebufferBridge.kext
  [ -d "$FK" ] || die "$KD: no NVGFramebufferBridge.kext (kernel/nvgfb/build_kext.sh bridge ... OUT; give OUT)"
  [ "$($PB -c 'Print :CFBundleIdentifier' "$FK/Contents/Info.plist")" = com.theformidable.xnu-nvg.NVGFramebufferBridge ] \
    || die "$FK is not the NVGFramebuffer bridge"
  backup; first_switch
  put_kext "$FK" com.theformidable.xnu-nvg.NVGFramebufferBridge
  enable_set "NVGFramebufferBridge.kext|Contents/MacOS/NVGFramebuffer|F1: NVGFramebuffer bridge (xnu-nvg)"
  set_profile f1 "$(profile_args "$F1DROP $K1ARGS" "$F1ARGS")"
  fi
  ;;
uvm)
  [ -f "$STATE" ] || die "the stick was never switched to K1 or F1"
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
