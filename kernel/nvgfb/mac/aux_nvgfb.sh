#!/bin/bash
# NVGFramebuffer (target, on NVGDisplay) in the auxiliary kernel collection (/Library/Extensions). OpenCore cannot
# inject it into the SystemKC, where IOGraphicsFamily resides. Build a test collection first and check it
# holds every kext of the current one plus (or minus) ours, keep a backup.
#
#   sudo aux_nvgfb.sh check   <kext>            test collection only, nothing changed
#   sudo aux_nvgfb.sh install <kext>            copy to /L/E, rebuild the collection, restart after
#   sudo aux_nvgfb.sh remove  target            delete from /L/E, rebuild the collection
set -u
export PATH=/usr/bin:/bin:/usr/sbin:/sbin
EXT=/Library/Extensions
# Apple's own auxiliary kexts (rvictl's com.apple.nke.rvi, AppleMobileDevice) live here; the collection must keep them
# (2026-12-04: the check stopped with "lost com.apple.nke.rvi" when only /L/E was the repository).
AEXT=/Library/Apple/System/Library/Extensions
KB=/System/Library/KernelCollections/BootKernelExtensions.kc; KS=/System/Library/KernelCollections/SystemKernelExtensions.kc
KC=/Library/KernelCollections/AuxiliaryKernelExtensions.kc
die() { echo "aux_nvgfb: $*" >&2; echo "RESULT failed"; exit 1; }
MODE=${1:-}; SRC=${2:-}
case "$MODE" in
  check|install) [ -d "$SRC" ] || die "no kext at '$SRC'"
                 ID=$(/usr/libexec/PlistBuddy -c "Print :CFBundleIdentifier" "$SRC/Contents/Info.plist" 2>/dev/null) ;;
  remove) [ "$SRC" = target ] || die "remove target"; ID=com.theformidable.xnu-nvg.NVGFramebuffer ;;
  *) die "usage: aux_nvgfb.sh check|install <kext> | remove target";;
esac
case "$ID" in
  com.theformidable.xnu-nvg.NVGFramebuffer) NAME=NVGFramebuffer;;
  *) die "'$SRC' is not the independent NVGFramebuffer target ($ID)";;
esac
DST=$EXT/$NAME.kext
[ "$(id -u)" = 0 ] || die "run with sudo"
if [ "$MODE" != remove ]; then
  [ "$(basename "$SRC")" = "$NAME.kext" ] || die "$SRC must be named $NAME.kext"
  /usr/libexec/PlistBuddy -c "Print :OSBundleLibraries" "$SRC/Contents/Info.plist" | grep -qE "xnu-nvg\.(NVGDisplay|XnuNvgRM|NVGRM)" \
    && die "this kext links a kext that only the USB stick injects: it would break the auxiliary collection on the normal boot"
fi
MAJOR=$(sw_vers -productVersion | cut -d. -f1)
KARG=(); [ "$MAJOR" -ge 13 ] && KARG=(--allow-missing-kdk)
AREPO=(); [ -d "$AEXT" ] && AREPO=(--repository "$AEXT")
T=$(mktemp -d /tmp/nvgfb-aux.XXXXXX) || die "mktemp"
ids() { grep -v '^/' | grep -oE '[A-Za-z][A-Za-z0-9-]*(\.[A-Za-z0-9_-]+){2,}' | sort -u; }   # bundle identifiers in kmutil inspect output
BEFORE=$(kmutil inspect -a x86_64 -A "$KC" 2>/dev/null | ids | grep -vxF "$ID")
echo "current auxiliary collection: $(printf '%s\n' "$BEFORE" | grep -c .) kexts"

# stage /L/E as it will be, then build the collection from that stage
mkdir -p "$T/repo"
for x in "$EXT"/*.kext; do [ -d "$x" ] || continue; [ "$x" = "$DST" ] && continue; cp -R "$x" "$T/repo/" || die "stage $x"; done
[ "$MODE" != remove ] && { cp -R "$SRC" "$T/repo/$NAME.kext" || die "stage $NAME"; }
chown -R root:wheel "$T/repo" && chmod -R go-w "$T/repo" || die "permissions"
kmutil create -n aux --volume-root / ${KARG[@]+"${KARG[@]}"} -B "$KB" -S "$KS" --repository "$T/repo" ${AREPO[@]+"${AREPO[@]}"} -A "$T/aux.kc" -z >"$T/kmutil.log" 2>&1 \
  || { tail -20 "$T/kmutil.log"; die "the test collection could not be built (log above); nothing was changed"; }
INS=$(kmutil inspect -a x86_64 -A "$T/aux.kc" 2>/dev/null | ids) || die "cannot read the test collection"
for b in $BEFORE; do printf '%s\n' "$INS" | grep -qxF "$b" || { tail -20 "$T/kmutil.log"; die "the test collection lost $b; nothing was changed"; }; done
if [ "$MODE" = remove ]; then printf '%s\n' "$INS" | grep -qxF "$ID" && die "$NAME is still in the test collection"
else printf '%s\n' "$INS" | grep -qxF "$ID" || { tail -20 "$T/kmutil.log"; die "kmutil left $NAME out (log above); nothing was changed"; }; fi
echo "test collection OK: every current kext kept, $NAME $([ "$MODE" = remove ] && echo absent || echo present)"
[ "$MODE" = check ] && { echo "RESULT check passed, nothing installed ($T)"; exit 0; }

BK=/Library/Application\ Support/xnu-nvg/aux-backup-$(date +%Y%m%d-%H%M%S)
mkdir -p "$BK" || die "cannot create $BK"
[ -f "$KC" ] && { cp -p "$KC" "$BK/" || die "cannot back up $KC"; }
[ -d "$DST" ] && { mv "$DST" "$BK/" || die "cannot set aside the old $NAME"; }
{ echo '#!/bin/sh'; echo "# puts back the auxiliary collection and $NAME.kext (or its absence) from before $(date)"
  echo "rm -rf \"$DST\""
  [ -d "$BK/$NAME.kext" ] && echo "cp -Rp \"$BK/$NAME.kext\" \"$DST\""
  if [ -f "$BK/$(basename "$KC")" ]; then echo "cp -p \"$BK/$(basename "$KC")\" \"$KC\""; else echo "rm -f \"$KC\""; fi; } > "$BK/restore.sh"
chmod 755 "$BK/restore.sh"; echo "to undo: sudo \"$BK/restore.sh\""
if [ "$MODE" = install ]; then cp -R "$T/repo/$NAME.kext" "$DST" || die "cannot copy $NAME (backup in $BK)"; fi
kmutil create -n aux --volume-root / ${KARG[@]+"${KARG[@]}"} -B "$KB" -S "$KS" --repository "$EXT" ${AREPO[@]+"${AREPO[@]}"} -A "$KC.xnu-nvg-new" -z >"$T/kmutil2.log" 2>&1 \
  || { tail -20 "$T/kmutil2.log"; die "the collection could not be built (backup in $BK; /L/E already changed)"; }
mv -f "$KC.xnu-nvg-new" "$KC" || die "cannot publish the collection (backup in $BK)"
echo "backup: $BK"
echo "RESULT $MODE $NAME done: restart to use it ($NAME only starts with nvgfb=1)"
