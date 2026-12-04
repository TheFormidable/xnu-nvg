#!/bin/bash
# NVGFramebufferBridge in the auxiliary kernel collection (/Library/Extensions), approved by Isaac 2026-12-04 07:28Z.
# OpenCore cannot inject it (it injects into the boot collection; IOGraphicsFamily is only in the system one).
# Installed it is inert: it never starts without nvgfb=1, and on the normal boot NVRMFB (probe 1000) takes the
# NVRMDisplay nub before the bridge (900) is tried. Same kmutil method as the fork's installer: build a test
# collection first, check it holds every kext of the current one plus (or minus) the bridge, keep a backup.
#
#   sudo aux_bridge.sh check   <NVGFramebufferBridge.kext>   test collection only, nothing changed
#   sudo aux_bridge.sh install <NVGFramebufferBridge.kext>   copy to /L/E, rebuild the collection, restart after
#   sudo aux_bridge.sh remove                                 delete from /L/E, rebuild the collection
set -u
export PATH=/usr/bin:/bin:/usr/sbin:/sbin
ID=com.theformidable.xnu-nvg.NVGFramebufferBridge
EXT=/Library/Extensions; DST=$EXT/NVGFramebufferBridge.kext
KB=/System/Library/KernelCollections/BootKernelExtensions.kc; KS=/System/Library/KernelCollections/SystemKernelExtensions.kc
KC=/Library/KernelCollections/AuxiliaryKernelExtensions.kc
die() { echo "aux_bridge: $*" >&2; echo "RESULT failed"; exit 1; }
MODE=${1:-}; SRC=${2:-}
case "$MODE" in check|install) [ -d "$SRC" ] || die "no kext at '$SRC'";; remove) ;; *) die "usage: aux_bridge.sh check|install <kext> | remove";; esac
[ "$(id -u)" = 0 ] || die "run with sudo"
if [ "$MODE" != remove ]; then
  /usr/libexec/PlistBuddy -c "Print :CFBundleIdentifier" "$SRC/Contents/Info.plist" 2>/dev/null | grep -qx "$ID" || die "$SRC is not $ID"
  /usr/libexec/PlistBuddy -c "Print :OSBundleLibraries" "$SRC/Contents/Info.plist" | grep -q "xnu-nvg.NVGDisplay" && die "this kext links NVGDisplay: not for the auxiliary collection"
fi
MAJOR=$(sw_vers -productVersion | cut -d. -f1)
KARG=(); [ "$MAJOR" -ge 13 ] && KARG=(--allow-missing-kdk)
T=$(mktemp -d /tmp/nvgfb-aux.XXXXXX) || die "mktemp"
ids() { grep -oE '[A-Za-z][A-Za-z0-9-]*(\.[A-Za-z0-9_-]+){2,}' | sort -u; }   # bundle identifiers in kmutil inspect output
BEFORE=$(kmutil inspect -a x86_64 -A "$KC" 2>/dev/null | ids | grep -vxF "$ID")
echo "current auxiliary collection: $(printf '%s\n' "$BEFORE" | grep -c .) kexts"

# stage /L/E as it will be, then build the collection from that stage
mkdir -p "$T/repo"
for x in "$EXT"/*.kext; do [ -d "$x" ] || continue; [ "$x" = "$DST" ] && continue; cp -R "$x" "$T/repo/" || die "stage $x"; done
[ "$MODE" != remove ] && { cp -R "$SRC" "$T/repo/NVGFramebufferBridge.kext" || die "stage the bridge"; }
chown -R root:wheel "$T/repo" && chmod -R go-w "$T/repo" || die "permissions"
kmutil create -n aux --volume-root / "${KARG[@]}" -B "$KB" -S "$KS" --repository "$T/repo" -A "$T/aux.kc" -z >"$T/kmutil.log" 2>&1 \
  || { tail -20 "$T/kmutil.log"; die "the test collection could not be built (log above); nothing was changed"; }
INS=$(kmutil inspect -a x86_64 -A "$T/aux.kc" 2>/dev/null) || die "cannot read the test collection"
for b in $BEFORE; do printf '%s\n' "$INS" | grep -qF "$b" || { tail -20 "$T/kmutil.log"; die "the test collection lost $b; nothing was changed"; }; done
if [ "$MODE" = remove ]; then printf '%s\n' "$INS" | grep -qF "$ID" && die "the bridge is still in the test collection"
else printf '%s\n' "$INS" | grep -qF "$ID" || { tail -20 "$T/kmutil.log"; die "kmutil left the bridge out (log above); nothing was changed"; }; fi
echo "test collection OK: every current kext kept, bridge $([ "$MODE" = remove ] && echo absent || echo present)"
[ "$MODE" = check ] && { echo "RESULT check passed, nothing installed ($T)"; exit 0; }

BK=/Library/Application\ Support/xnu-nvg/aux-backup-$(date +%Y%m%d-%H%M%S)
mkdir -p "$BK" || die "cannot create $BK"
[ -f "$KC" ] && { cp -p "$KC" "$BK/" || die "cannot back up $KC"; }
[ -d "$DST" ] && { mv "$DST" "$BK/" || die "cannot set aside the old bridge"; }
if [ "$MODE" = install ]; then cp -R "$T/repo/NVGFramebufferBridge.kext" "$DST" || die "cannot copy the bridge (backup in $BK)"; fi
kmutil create -n aux --volume-root / "${KARG[@]}" -B "$KB" -S "$KS" --repository "$EXT" -A "$KC.xnu-nvg-new" -z >"$T/kmutil2.log" 2>&1 \
  || { tail -20 "$T/kmutil2.log"; die "the collection could not be built (backup in $BK; /L/E already changed)"; }
mv -f "$KC.xnu-nvg-new" "$KC" || die "cannot publish the collection (backup in $BK)"
echo "backup: $BK"
echo "RESULT $MODE done: restart to use it (the bridge only starts with nvgfb=1)"
