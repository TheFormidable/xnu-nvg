#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Install firmware extracted from the exact, pinned NVIDIA runfile. No vendor installer is executed here.
#
#   sudo kernel/k1/install_firmware.sh ~/Downloads/NVIDIA-Linux-x86_64-620.70.06.run
#   or: python3 prepare_driver.py --version <ver> --download; sudo kernel/k1/install_firmware.sh <ver> [vendor-local/<ver>/firmware]
#
# The manifest binds file names, lengths and hashes to the pinned runfile. The
# generator verifies every byte before installation and before K1 embeds the
# same profile. Existing destination files are replaced as one directory swap.
set -euo pipefail
PATH=/usr/bin:/bin:/usr/sbin:/sbin
ROOT=$(cd "$(dirname "$0")/../.." && pwd -P)
die() { echo "STOP: $*" >&2; exit 1; }
[ "$(id -u)" = 0 ] || die "run with sudo"
VER=${1:-620.85.02}
FROM=${2:-"$ROOT/vendor-local/$VER/firmware"}
RUN_TMP=""
case "$VER" in
  *.run)   # old form: install_firmware.sh NVIDIA-Linux-x86_64-<ver>.run; extracted (not executed) as the invoking user
    RUN=$VER; VER=$(basename "$RUN" .run); VER=${VER#NVIDIA-Linux-x86_64-}
    [ -n "${SUDO_USER:-}" ] || die "run through sudo from your own account, or pass the version and an extracted firmware directory"
    RUN_TMP=$(sudo -u "$SUDO_USER" mktemp -d /tmp/xnvg-fw.XXXXXX) || die "cannot create extraction directory"
    sudo -u "$SUDO_USER" python3 "$ROOT/prepare_driver.py" --version "$VER" --archive "$RUN" --dest "$RUN_TMP/driver" \
      || die "extraction of $RUN failed"
    FROM="$RUN_TMP/driver/firmware";;
esac
case "$VER" in 620.70.06|620.85.02) ;; *) die "unsupported NVIDIA version: $VER";; esac
python3 "$ROOT/kernel/k1/gen_firmware_profile.py" --version "$VER" --firmware-dir "$FROM" --validate-only \
  || die "source firmware is not verified for $VER; run prepare_driver.py first"
BASE="/Library/Application Support/xnu-nvg/firmware"
DST="$BASE/$VER"
mkdir -p "$BASE" || die "cannot create $BASE"
TMP=$(mktemp -d "$BASE/.$VER.install.XXXXXX") || die "cannot create staging directory"
BACKUP=""
cleanup() {
  [ -z "$RUN_TMP" ] || rm -rf "$RUN_TMP"
  [ -z "$TMP" ] || [ ! -d "$TMP" ] || rm -rf "$TMP"
  if [ -n "$BACKUP" ] && [ -d "$BACKUP" ]; then
    [ ! -d "$DST" ] || rm -rf "$DST"
    mv "$BACKUP" "$DST"
  fi
}
trap cleanup EXIT
for f in gsp_ga10x.bin ucodes_ga10x.bin gsp_tu10x.bin ucodes_tu10x.bin; do
  [ -e "$FROM/$f" ] || continue
  [ -f "$FROM/$f" ] && [ ! -L "$FROM/$f" ] || die "$FROM/$f is not a regular file"
  cp "$FROM/$f" "$TMP/$f" || die "copy failed: $f"
done
[ ! -f "$FROM/manifest.json" ] || cp "$FROM/manifest.json" "$TMP/manifest.json" || die "firmware manifest copy failed"
python3 "$ROOT/kernel/k1/gen_firmware_profile.py" --version "$VER" --firmware-dir "$TMP" --validate-only \
  || die "staged firmware validation failed"
chown -R root:wheel "$TMP"
chmod 0755 "$TMP"
find "$TMP" -type f -exec chmod 0644 {} +
chown root:wheel "$BASE"
chmod 0755 "$BASE"
if [ -d "$DST" ]; then
  BACKUP="$BASE/.$VER.previous.$$"
  mv "$DST" "$BACKUP" || die "could not stage previous firmware directory"
fi
if ! mv "$TMP" "$DST"; then
  [ -z "$BACKUP" ] || mv "$BACKUP" "$DST"
  BACKUP=""
  die "atomic firmware directory install failed"
fi
TMP=""
python3 "$ROOT/kernel/k1/gen_firmware_profile.py" --version "$VER" --firmware-dir "$DST" --validate-only \
  || die "installed firmware failed post-copy validation"
[ -z "$BACKUP" ] || rm -rf "$BACKUP"
BACKUP=""
echo "FIRMWARE_INSTALL PASS version=$VER path=$DST"
