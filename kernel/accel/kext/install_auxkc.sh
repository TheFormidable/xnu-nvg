#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# NVGAccelerator into the auxiliary kernel collection (A3m, 2508c38b:docs/historico/diseno/NVGA-A3m-metal.md §6). Run as root, by Isaac.
#
#   sudo kernel/accel/kext/install_auxkc.sh check   OUT_DIR    # test collection only: changes nothing
#   sudo kernel/accel/kext/install_auxkc.sh install OUT_DIR    # backup, install, rebuild the auxKC
#   sudo kernel/accel/kext/install_auxkc.sh remove  [BACKUP]   # take it out again (or restore a backup's collection)
#
# OUT_DIR is the output of kext/build_kext.sh (NVGA A3m BUILD PASS, SHA256SUMS). The kext loads only with boot-args
# nvga=1 and nvgaccel=1 and only under XnuNvgRM (K1): on the normal boot it is in the collection but never probes.
# Like the reference driver's installer (package/install.sh), which built this Mac's collection: kmutil first builds a test
# collection from /Library/Extensions plus the new kext in a private folder; the install goes ahead only if that
# collection holds NVGAccelerator and every bundle the current collection holds. Then the current collection is backed
# up (with a restore.sh beside it), the kext copied, the live collection built beside the old one, checked the same way,
# and only then moved into place. Every step stops on the first failure with nothing half-changed.
set -uo pipefail
PATH=/usr/bin:/bin:/usr/sbin:/sbin
ID=com.theformidable.xnu-nvg.NVGAccelerator
EXT=/Library/Extensions; KC=/Library/KernelCollections/AuxiliaryKernelExtensions.kc
KB=/System/Library/KernelCollections/BootKernelExtensions.kc; KS=/System/Library/KernelCollections/SystemKernelExtensions.kc
K=/System/Library/Kernels/kernel
# Apple's own kexts outside the System KC (com.apple.nke.rvi, RemoteVirtualInterface, in this Mac's collection). macOS
# builds the auxiliary collection from both folders; the first check (22:10Z, out3) built from /Library/Extensions alone
# and lost rvi, and stopped there as it must.
APPLE_EXT=/Library/Apple/System/Library/Extensions
KARG=(--allow-missing-kdk); [ -f "$K" ] && KARG+=(--kernel "$K")
T=""; NEWKC=""
cleanup() { [ -n "$T" ] && rm -rf "$T"; [ -n "$NEWKC" ] && rm -f "$NEWKC"; }
trap cleanup EXIT
die() { echo "STOP: $*"; exit 1; }
[ "$(uname -s)" = Darwin ] || die "macOS only"
[ "$(id -u)" = 0 ] || die "needs root (sudo)"
MODE=${1:?usage: install_auxkc.sh check|install OUT_DIR | remove [BACKUP]}

ids_of() { kmutil inspect -a x86_64 -A "$1" 2>/dev/null | grep -oE '[a-zA-Z][a-zA-Z0-9-]*(\.[a-zA-Z0-9_-]+){2,}' | sort -u; }

build_collection() {   # <repository> <output>: that repository plus Apple's, as macOS builds it
  local apple=(); [ -d "$APPLE_EXT" ] && apple=(--repository "$APPLE_EXT")
  kmutil create -n aux --volume-root / "${KARG[@]}" -B $KB -S $KS --repository "$1" ${apple[@]+"${apple[@]}"} -A "$2" -z > "$2.log" 2>&1 \
    || { tail -20 "$2.log"; return 1; }
  [ -s "$2" ]
}

added() {   # <collection> <ids file>: bundles the collection holds that the file does not (shown, never a failure)
  ids_of "$1" | grep -vFxf "$2" | grep -vFx "$ID" | sed 's/^/   added: /' || true
}

holds_all() {   # <collection> <ids file>: the collection holds every id of the file
  local have; have=$(ids_of "$1") || return 1
  while read -r i; do [ -z "$i" ] || printf '%s\n' "$have" | grep -Fxq "$i" || { echo "   missing: $i"; return 1; }; done < "$2"
}

if [ "$MODE" = remove ]; then
  BK=${2:-}
  if [ -n "$BK" ]; then
    [ -f "$BK/AuxiliaryKernelExtensions.kc" ] || [ -f "$BK/no-collection" ] || die "$BK has no collection"
    rm -rf "$EXT/NVGAccelerator.kext"
    [ -d "$BK/NVGAccelerator.kext" ] && ditto "$BK/NVGAccelerator.kext" "$EXT/NVGAccelerator.kext"
    if [ -f "$BK/no-collection" ]; then rm -f "$KC"; else cp -p "$BK/AuxiliaryKernelExtensions.kc" "$KC"; fi || die "restore the collection from $BK"
    echo "restored from $BK; reboot to use it"; exit 0
  fi
  [ -d "$EXT/NVGAccelerator.kext" ] || die "NVGAccelerator is not installed"
  T=$(mktemp -d /var/tmp/nvga.XXXX) || die "mktemp"
  ids_of "$KC" | grep -vFx "$ID" > "$T/want.txt"
  mv "$EXT/NVGAccelerator.kext" "$T/NVGAccelerator.kext.removed" || die "move the kext out"
  NEWKC="$KC.nvga-new"; rm -f "$NEWKC"
  if ! build_collection "$EXT" "$NEWKC" || ! holds_all "$NEWKC" "$T/want.txt"; then
    mv "$T/NVGAccelerator.kext.removed" "$EXT/NVGAccelerator.kext"; die "the collection without NVGA could not be built; nothing changed"
  fi
  mv -f "$NEWKC" "$KC" && NEWKC="" || die "publish the collection"
  echo "NVGAccelerator removed; reboot to use the new collection"; exit 0
fi

O=$(cd "${2:?OUT_DIR}" && pwd) || exit 1
NEW=$O/NVGAccelerator.kext
grep -q '^NVGA A3m BUILD PASS$' "$O/nvga-a3m-build.txt" 2>/dev/null || die "$O is not a passing build_kext.sh output"
(cd "$O" && shasum -a 256 -c SHA256SUMS > /dev/null) || die "SHA256SUMS of $O do not match"
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$NEW/Contents/Info.plist")" = "$ID" ] || die "not $ID"

echo "1. test collection (private folder, nothing installed)"
T=$(mktemp -d /var/tmp/nvga.XXXX) && mkdir -p "$T/repo" || die "mktemp"
ids_of "$KC" | grep -vFx "$ID" > "$T/want.txt"
# a Mac that never had a third-party kext has no auxiliary collection yet: this makes the first one
if [ -f "$KC" ]; then [ -s "$T/want.txt" ] || ids_of "$KC" | grep -Fxq "$ID" || die "cannot read the bundles of the current collection"
else echo "   no auxiliary collection yet: a new one"; mkdir -p "${KC%/*}" || die "${KC%/*}"; fi
echo "   the current collection holds $(wc -l < "$T/want.txt" | tr -d ' ') bundles"
for x in "$EXT"/*.kext; do [ -d "$x" ] || continue; [ "$(basename "$x")" = NVGAccelerator.kext ] && continue; cp -R "$x" "$T/repo/" || die "stage $x"; done
cp -R "$NEW" "$T/repo/" || die "stage NVGAccelerator"
# macOS 26 kmutil silently skips kexts not owned by root (the reference driver's installer found it)
chown -R root:wheel "$T/repo" && chmod -R go-w "$T/repo" || die "permissions of the test repository"
build_collection "$T/repo" "$T/aux.kc" || die "kmutil could not build the test collection (log above); nothing changed"
holds_all "$T/aux.kc" "$T/want.txt" || die "the test collection lost a bundle the current one has; nothing changed"
ids_of "$T/aux.kc" | grep -Fxq "$ID" || { tail -20 "$T/aux.kc.log"; die "kmutil left NVGAccelerator out (log above); nothing changed"; }
added "$T/aux.kc" "$T/want.txt"
echo "   PASS: the test collection holds NVGAccelerator and every bundle of the current one"
[ "$MODE" = check ] && { echo "CHECK PASS (nothing changed)"; exit 0; }
[ "$MODE" = install ] || die "unknown mode $MODE"

BK=$(mktemp -d "/Library/Application Support/xnu-nvg-backup-$(date +%Y%m%d-%H%M%S).XXXX") || die "backup folder"
echo "2. backup -> $BK"
if [ -f "$KC" ]; then cp -p "$KC" "$BK/AuxiliaryKernelExtensions.kc" || die "back up the collection"; else : > "$BK/no-collection"; fi
[ -d "$EXT/NVGAccelerator.kext" ] && { ditto "$EXT/NVGAccelerator.kext" "$BK/NVGAccelerator.kext" || die "back up the old kext"; }
cat > "$BK/restore.sh" <<EOR
#!/bin/bash
# puts back the auxiliary collection (and NVGAccelerator.kext, or its absence) from before $(date)
exec "$BK/install_auxkc.sh" remove "$BK"
EOR
chmod 755 "$BK/restore.sh" && cp -p "$0" "$BK/install_auxkc.sh" || die "write the restore script"

echo "3. install and build the live collection beside the current one"
rm -rf "$EXT/NVGAccelerator.kext" && ditto "$NEW" "$EXT/NVGAccelerator.kext" || die "copy the kext (restore: sudo $BK/restore.sh)"
chown -R root:wheel "$EXT/NVGAccelerator.kext" && chmod -R go-w "$EXT/NVGAccelerator.kext" || die "kext permissions (restore: sudo $BK/restore.sh)"
NEWKC="$KC.nvga-new"; rm -f "$NEWKC"
build_collection "$EXT" "$NEWKC" || die "live collection build failed; the current one is untouched (restore the kext: sudo $BK/restore.sh)"
holds_all "$NEWKC" "$T/want.txt" && ids_of "$NEWKC" | grep -Fxq "$ID" \
  || die "the live collection is incomplete; the current one is untouched (sudo $BK/restore.sh)"
mv -f "$NEWKC" "$KC" && NEWKC="" || die "publish the collection (sudo $BK/restore.sh)"
echo "INSTALL PASS: NVGAccelerator is in the auxiliary collection from the next boot."
echo "   It probes only with boot-args nvga=1 nvgaccel=1 under XnuNvgRM (K1). To undo: sudo \"$BK/restore.sh\""
