#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# B1/B4: xnu-nvg from the internal disk, without the K1 stick. Isaac 16-dic (card): prepare everything, install only with
# his OK. What "instalar" changes, all of it undone by "vuelta-atras" (and by the boot guard itself, see below):
#   - /Library/Extensions + the auxiliary kernel collection: XnuNvgRM, NVGDisplay, NVGAccelerator, NVGFramebuffer.
#     NVGAccelerator and NVGFramebuffer get IOResourceMatch xnvg-guard-on, so they match only when XnuNvgRM opened its gate.
#   - the internal disk's OpenCore config.plist: boot-args gain "xnvg=1 xnvgguard=1" (+ --args), nothing else.
#   - the boot guard: org.theformidable.xnu-nvg.bootguard (tools/install/xnvg-bootguard.sh) and its restore.sh.
# The guard: XnuNvgRM counts starts in NVRAM xnvg-starts; two without a stable desktop and the driver stays off (the Mac
# comes up on the firmware's framebuffer), and the job puts the previous collection and config.plist back and restarts.
# One boot without the driver: -xnvgoff in OpenCore's boot picker (or remove xnvg=1).
#
#   tools/install/xnvg_interno.sh plan DIR [--args "..."]             changes nothing: what instalar would do, in DIR/interno/
#   sudo tools/install/xnvg_interno.sh instalar DIR --confirmo-disco-interno [--args "..."]
#   sudo tools/install/xnvg_interno.sh vuelta-atras                   the newest backup's restore.sh
#   tools/install/xnvg_interno.sh estado
# DIR holds XnuNvgRM.kext, NVGDisplay.kext, NVGAccelerator.kext and NVGFramebuffer.kext (the builds' OUT_DIRs copied in).
set -uo pipefail
PATH=/usr/bin:/bin:/usr/sbin:/sbin
PB=/usr/libexec/PlistBuddy
G=7C436110-AB2A-4BBB-A880-FE41995C9F82
X=$(cd "$(dirname "$0")/../.." && pwd)
EXT=/Library/Extensions; KC=/Library/KernelCollections/AuxiliaryKernelExtensions.kc
KB=/System/Library/KernelCollections/BootKernelExtensions.kc; KS=/System/Library/KernelCollections/SystemKernelExtensions.kc
K=/System/Library/Kernels/kernel; APPLE_EXT=/Library/Apple/System/Library/Extensions
ST="/Library/Application Support/xnu-nvg/bootguard"
JOB=org.theformidable.xnu-nvg.bootguard; JOBP=/Library/LaunchDaemons/$JOB.plist
KEXTS="XnuNvgRM NVGDisplay NVGAccelerator NVGFramebuffer"
GATED="NVGAccelerator NVGFramebuffer"   # wait for xnvg-guard-on
BASEARGS="xnvg=1 xnvgguard=1"
# the driver of reference's own switches (its kexts are not installed): left out, as kernel/k1/k1_usb.sh does
LEGACY_DROP="nvfb=1 nvaccel=1 nvfbheads=4 nvfbhidpi=1 -nvoff -nmdrmoff -nvkmsnosmooth"
die() { echo "STOP: $*"; exit 1; }
[ "$(uname -s)" = Darwin ] || die "macOS only"
cmd=${1:-}; shift || true
DIR=""; CONFIRM=0; EXTRA=""
case "$cmd" in plan|instalar) DIR=${1:?DIR}; shift;; esac
while [ $# -gt 0 ]; do
  case "$1" in
    --confirmo-disco-interno) CONFIRM=1; shift;;
    --args) EXTRA=${2:?--args "..."}; shift 2;;
    *) die "unknown option $1";;
  esac
done

# --- the internal OpenCore: the EFI partition of the disk macOS started from, with OpenCore on it ---------------------
efi_find() {
  local root dev v
  root=$(diskutil info / | sed -n 's/^ *APFS Physical Store: *//p' | sed 's/s[0-9]*$//')
  [ -n "$root" ] || root=$(diskutil info / | sed -n 's/^ *Part of Whole: *//p')
  [ -n "$root" ] || return 1
  dev=$(diskutil list "$root" | awk '$2 == "EFI" {print $NF; exit}')
  [ -n "$dev" ] || return 1
  v=$(diskutil info "$dev" | sed -n 's/^ *Mount Point: *//p')
  if [ -z "$v" ]; then diskutil mount readOnly "$dev" >/dev/null 2>&1 || diskutil mount "$dev" >/dev/null 2>&1 || { EFIDEV=$dev; return 4; }
    v=$(diskutil info "$dev" | sed -n 's/^ *Mount Point: *//p'); fi
  # instalar writes config.plist: a read-only mount (the plan's) is mounted again for writing
  if [ "${EFI_RW:-0}" = 1 ] && diskutil info "$dev" | grep -qi 'Volume Read-Only: *Yes'; then
    diskutil unmount "$dev" >/dev/null 2>&1 && diskutil mount "$dev" >/dev/null 2>&1 || { EFIDEV=$dev; return 5; }
    v=$(diskutil info "$dev" | sed -n 's/^ *Mount Point: *//p')
    diskutil info "$dev" | grep -qi 'Volume Read-Only: *Yes' && { EFIDEV=$dev; return 5; }
  fi
  [ "$(diskutil info "$dev" | sed -n 's/^ *Device Location: *//p')" = Internal ] || return 2
  [ -f "$v/EFI/OC/OpenCore.efi" ] && [ -f "$v/EFI/OC/config.plist" ] || return 3
  EFIDEV=$dev; EFIV=$v; C=$v/EFI/OC/config.plist
}
new_args() {  # the config's boot-args without any earlier xnvg/xnvgguard, plus ours
  local cur t; cur=$($PB -c "Print :NVRAM:Add:$G:boot-args" "$C" 2>/dev/null)
  for t in $LEGACY_DROP; do cur=$(echo " $cur " | sed "s/ $t / /g"); done
  for t in $BASEARGS $EXTRA; do cur=$(echo " $cur " | sed "s/ ${t%%=*}=[^ ]* / /g; s/ $t / /g"); done
  echo "$cur $BASEARGS $EXTRA" | tr -s ' ' | sed 's/^ //; s/ $//'
}
check_dir() {
  local k
  for k in $KEXTS; do [ -d "$DIR/$k.kext" ] || die "$DIR/$k.kext missing"; done
  [ "$($PB -c 'Print :CFBundleIdentifier' "$DIR/XnuNvgRM.kext/Contents/Info.plist")" = com.theformidable.xnu-nvg.NVGRM ] || die "XnuNvgRM.kext is not NVGRM"
}
ids_of() { kmutil inspect -a x86_64 -A "$1" 2>/dev/null | grep -v '^/' | grep -oE '[A-Za-z][A-Za-z0-9-]*(\.[A-Za-z0-9_-]+){2,}' | sort -u; }
id_of() { $PB -c 'Print :CFBundleIdentifier' "$1/Contents/Info.plist"; }
stage() {  # stage OUT: our kexts, the gated ones with IOResourceMatch on every personality, owned by root, re-signed
  local out=$1 k p n
  mkdir -p "$out"
  for k in $KEXTS; do
    rm -rf "${out:?}/$k.kext"; cp -R "$DIR/$k.kext" "$out/"
    case " $GATED " in *" $k "*)
      p=$out/$k.kext/Contents/Info.plist
      for n in $($PB -c 'Print :IOKitPersonalities' "$p" 2>/dev/null | awk '/^    [^ ].* = Dict \{/{print $1}'); do
        $PB -c "Delete :IOKitPersonalities:$n:IOResourceMatch" "$p" 2>/dev/null
        $PB -c "Add :IOKitPersonalities:$n:IOResourceMatch string xnvg-guard-on" "$p" || die "IOResourceMatch $k $n"
      done
      codesign -s - --force "$out/$k.kext" >/dev/null 2>&1 || die "re-sign $k";;
    esac
  done
  [ "$(id -u)" = 0 ] && chown -R root:wheel "$out"
  return 0
}
make_repo() {  # make_repo DIR STAGE: today's kexts of /Library/Extensions (ours replaced) plus ours, owned by root
  local r=$1 x
  mkdir -p "$r" || return 1
  for x in "$EXT"/*.kext; do
    [ -d "$x" ] || continue
    case " $KEXTS " in *" $(basename "$x" .kext) "*) continue;; esac
    cp -R "$x" "$r/" || return 1
  done
  cp -R "$2"/*.kext "$r/" || return 1
  # kmutil skips kexts not owned by root, and a repository under a user's folder (install_auxkc.sh found the first)
  chown -R root:wheel "$r" && chmod -R go-w "$r"
}
build_kc() {  # build_kc REPO OUT
  local apple=() karg=(--allow-missing-kdk); [ -d "$APPLE_EXT" ] && apple=(--repository "$APPLE_EXT"); [ -f "$K" ] && karg+=(--kernel "$K")
  kmutil create -n aux --volume-root / "${karg[@]}" -B $KB -S $KS --repository "$1" ${apple[@]+"${apple[@]}"} -A "$2" -z > "$2.log" 2>&1 \
    || { tail -20 "$2.log"; return 1; }
}
kc_has_all() {  # kc_has_all KC: every id of the current collection and ours
  local got want; got=$(ids_of "$1")
  want=$( { [ -f "$KC" ] && ids_of "$KC"; for k in $KEXTS; do id_of "$DIR/$k.kext"; done; } | sort -u)
  comm -23 <(echo "$want") <(echo "$got")
}

case "$cmd" in
plan)
  check_dir
  O=$DIR/interno; mkdir -p "$O"
  efi_find; rc=$?
  { echo "macOS $(sw_vers -productVersion) ($(sw_vers -buildVersion)) on $(diskutil info / | sed -n 's/^ *Volume Name: *//p')"
    case $rc in
      0) echo "internal OpenCore: $EFIV ($EFIDEV)"
         echo "boot-args now:   $($PB -c "Print :NVRAM:Add:$G:boot-args" "$C" 2>/dev/null)"
         echo "boot-args after: $(new_args)"
         $PB -c "Print :NVRAM:Delete:$G" "$C" 2>/dev/null | grep -q boot-args \
           && echo "OpenCore rewrites boot-args at each start: the config is enough" \
           || echo "OpenCore does NOT rewrite boot-args: instalar also sets them with nvram"
         echo "Kernel > Add of the internal config (NVIDIA kexts it injects would be offered the card too):"
         n=$($PB -c "Print :Kernel:Add" "$C" | grep -c 'BundlePath = '); i=0
         while [ $i -lt "$n" ]; do echo "  $($PB -c "Print :Kernel:Add:$i:BundlePath" "$C") enabled=$($PB -c "Print :Kernel:Add:$i:Enabled" "$C")"; i=$((i + 1)); done
         echo "csr-active-config: $($PB -c "Print :NVRAM:Add:$G:csr-active-config" "$C" 2>/dev/null | xxd -p 2>/dev/null)"
         echo "Kernel > Block: $($PB -c 'Print :Kernel:Block' "$C" 2>/dev/null | grep -c Identifier) entries ($($PB -c 'Print :Kernel:Block' "$C" 2>/dev/null | grep Identifier | tr -s ' ' | tr '\n' ' '))"
         cp "$C" "$O/config.plist.ahora"; cp "$C" "$O/config-xnvg.plist"
         $PB -c "Set :NVRAM:Add:$G:boot-args $(new_args)" "$O/config-xnvg.plist" && plutil -lint "$O/config-xnvg.plist" >/dev/null && echo "config-xnvg.plist: $O (lint ok)";;
      2) echo "STOP for instalar: the EFI partition of the start disk is not internal";;
      3) echo "STOP for instalar: no OpenCore on the start disk's EFI ($EFIDEV)";;
      4) echo "internal EFI $EFIDEV not mounted: mounting it (read-only) needs sudo; run: sudo $0 plan $DIR";;
      *) echo "STOP for instalar: no EFI partition found for the start disk";;
    esac
    echo "collection now: $( [ -f "$KC" ] && ids_of "$KC" | tr '\n' ' ')"
    for k in $KEXTS; do echo "kext $k: $(id_of "$DIR/$k.kext") $( [ -d "$EXT/$k.kext" ] && echo '(already in /Library/Extensions)')"; done
    stage "$O/stage" && for k in $GATED; do echo "staged $k: IOResourceMatch $($PB -c 'Print :IOKitPersonalities' "$O/stage/$k.kext/Contents/Info.plist" | grep -c xnvg-guard-on) personalities"; done
    echo "boot guard job: $JOBP -> $ST/xnvg-bootguard.sh"
    if [ "$(id -u)" = 0 ]; then
      R=$(mktemp -d /var/tmp/xnvg-plan.XXXX)
      if make_repo "$R/repo" "$O/stage" && build_kc "$R/repo" "$R/aux.kc"; then
        miss=$(kc_has_all "$R/aux.kc")
        if [ -z "$miss" ]; then echo "test collection: PASS (every bundle kept, ours in)"
        else echo "test collection: MISSING $(echo $miss)"; tail -15 "$R/aux.kc.log"; fi
      else echo "test collection: kmutil failed (log above)"; fi
      cp -f "$R/aux.kc.log" "$O/aux.kc.log" 2>/dev/null; rm -rf "$R"
    else echo "test collection: not built (needs sudo)"; fi
  } | tee "$O/plan.txt"
  echo "XNVG_INTERNO_PLAN done: $O/plan.txt (nothing changed)";;
instalar)
  [ "$(id -u)" = 0 ] || die "needs root (sudo)"
  [ $CONFIRM = 1 ] || die "pass --confirmo-disco-interno (Isaac's OK): this changes the internal disk's boot"
  check_dir; EFI_RW=1 efi_find || die "internal OpenCore not found or not writable (run plan)"
  plutil -lint "$C" >/dev/null || die "$C does not parse"
  stamp=$(date -u +%Y%m%dT%H%M%SZ); B="$ST/backup-$stamp"; mkdir -p "$B" || die "backup folder"
  T=$(mktemp -d /var/tmp/xnvg-int.XXXX); trap 'rm -rf "$T"' EXIT
  # 1. backup and its restore.sh, before anything changes
  [ -f "$KC" ] && cp -p "$KC" "$B/AuxiliaryKernelExtensions.kc"
  for k in $KEXTS; do [ -d "$EXT/$k.kext" ] && ditto "$EXT/$k.kext" "$B/ext/$k.kext"; done
  cp -p "$C" "$B/config.plist"; echo "$EFIDEV" > "$B/efi-dev"; nvram boot-args 2>/dev/null | cut -f2- > "$B/nvram-boot-args"
  cat > "$B/restore.sh" <<EOF
#!/bin/bash
# xnu-nvg internal install of $stamp: put back what was there before
PATH=/usr/bin:/bin:/usr/sbin:/sbin
B="$B"
for k in $KEXTS; do rm -rf "$EXT/\$k.kext"; [ -d "\$B/ext/\$k.kext" ] && ditto "\$B/ext/\$k.kext" "$EXT/\$k.kext"; done
if [ -f "\$B/AuxiliaryKernelExtensions.kc" ]; then cp -p "\$B/AuxiliaryKernelExtensions.kc" "$KC"; else rm -f "$KC"; fi
d=\$(cat "\$B/efi-dev"); v=\$(diskutil info "\$d" | sed -n 's/^ *Mount Point: *//p')
[ -n "\$v" ] || { diskutil mount "\$d" >/dev/null; v=\$(diskutil info "\$d" | sed -n 's/^ *Mount Point: *//p'); }
[ -n "\$v" ] && cp "\$B/config.plist" "\$v/EFI/OC/config.plist"
if [ -s "\$B/nvram-boot-args" ]; then nvram boot-args="\$(cat "\$B/nvram-boot-args")"; else nvram -d boot-args; fi
nvram -d xnvg-starts; nvram -d xnvg-ws-loop
launchctl bootout system/$JOB 2>/dev/null; rm -f "$JOBP"
echo "restored \$B; restart to boot as before"
EOF
  chmod 755 "$B/restore.sh"; ln -sfn "$B/restore.sh" "$ST/restore.sh"
  echo "backup: $B (restore: sudo $B/restore.sh)"
  # 2. the test collection: today's /Library/Extensions plus ours; every bundle of the current collection must stay
  stage "$T/stage"; make_repo "$T/repo" "$T/stage" || die "test repository"
  build_kc "$T/repo" "$T/aux.kc" || die "test collection failed (log above); nothing changed but the backup"
  miss=$(kc_has_all "$T/aux.kc"); [ -z "$miss" ] || die "test collection lacks: $miss; nothing changed but the backup"
  # 3. the kexts, then the live collection beside the old one, checked, then moved into place
  for k in $KEXTS; do rm -rf "${EXT:?}/$k.kext"; ditto "$T/stage/$k.kext" "$EXT/$k.kext" || { "$B/restore.sh"; die "copy $k"; }; done
  chown -R root:wheel $(for k in $KEXTS; do echo "$EXT/$k.kext"; done)
  build_kc "$EXT" "$KC.new" || { rm -f "$KC.new"; "$B/restore.sh"; die "live collection failed; restored"; }
  miss=$(kc_has_all "$KC.new"); [ -z "$miss" ] || { rm -f "$KC.new"; "$B/restore.sh"; die "live collection lacks $miss; restored"; }
  mv -f "$KC.new" "$KC" || { "$B/restore.sh"; die "collection move; restored"; }
  # 4. the boot guard job
  install -m 755 -o root -g wheel "$X/tools/install/xnvg-bootguard.sh" "$X/tools/install/xnvg-bootguard-ws.sh" "$ST/"
  cat > "$JOBP" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict><key>Label</key><string>$JOB</string>
<key>ProgramArguments</key><array><string>/bin/bash</string><string>$ST/xnvg-bootguard.sh</string></array>
<key>RunAtLoad</key><true/></dict></plist>
EOF
  chmod 644 "$JOBP"; chown root:wheel "$JOBP"
  # 5. boot-args last: until here the next boot is the one of before
  args=$(new_args)
  # PlistBuddy returns 0 even when it cannot write (read-only mount, 17-dic): read the value back
  $PB -c "Set :NVRAM:Add:$G:boot-args $args" "$C" 2>&1 | grep -q . && { "$B/restore.sh"; die "boot-args not written ($C read-only?); restored"; }
  [ "$($PB -c "Print :NVRAM:Add:$G:boot-args" "$C" 2>/dev/null)" = "$args" ] || { "$B/restore.sh"; die "boot-args not written ($C); restored"; }
  plutil -lint "$C" >/dev/null || { "$B/restore.sh"; die "config.plist no longer parses; restored"; }
  $PB -c "Print :NVRAM:Delete:$G" "$C" 2>/dev/null | grep -q boot-args || nvram boot-args="$args"
  nvram -d xnvg-starts 2>/dev/null; nvram -d xnvg-ws-loop 2>/dev/null
  echo "XNVG_INTERNO INSTALADO: boot-args \"$args\". Restart without the stick. Way back: sudo $B/restore.sh (or -xnvgoff in the picker)";;
vuelta-atras)
  [ "$(id -u)" = 0 ] || die "needs root (sudo)"
  [ -x "$ST/restore.sh" ] || die "no install to undo ($ST/restore.sh)"
  "$ST/restore.sh";;
estado)
  echo "boot-args: $(nvram boot-args 2>/dev/null | cut -f2-)"
  echo "xnvg-starts: $(nvram xnvg-starts 2>/dev/null | cut -f2- || echo none)"
  echo "job: $( [ -f "$JOBP" ] && echo installed || echo absent); backups: $(ls -d "$ST"/backup-* 2>/dev/null | wc -l | tr -d ' ')"
  for k in $KEXTS; do echo "$k: $( [ -d "$EXT/$k.kext" ] && echo in /Library/Extensions || echo absent) $(kextstat -l 2>/dev/null | grep -c "xnu-nvg.*$k" ) loaded"; done
  tail -5 /Library/Logs/xnvg-bootguard.log 2>/dev/null;;
*) sed -n '2,20p' "$0"; exit 2;;
esac
