#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# K1 (D-K20): put NVIDIA's 620.70.06 GSP firmware where NVGRM reads it, checked file by file.
#
#   sudo kernel/k1/install_firmware.sh SOURCE
#
# SOURCE is either NVIDIA's NVIDIA-Linux-x86_64-620.70.06.run (sha256 checked, then unpacked to a temporary folder) or a
# folder that already holds the files (for example the copy another driver installed). Only gsp_ga10x.bin,
# ucodes_ga10x.bin, gsp_tu10x.bin and ucodes_tu10x.bin are taken, and each only if its SHA-256 is the one in NVIDIA's
# package (the same files and sizes kernel/xnu/src/nvxnu_firmware.c checks by SHA-1). They are copied, never moved:
# the source is left as it was. Destination, root:wheel 0644, on the Data volume that both boots share:
#   /Library/Application Support/xnu-nvg/firmware/620.70.06/
# Nothing else is written. Undo: sudo rm -r "/Library/Application Support/xnu-nvg/firmware".
set -u
PATH=/usr/bin:/bin:/usr/sbin:/sbin
die() { echo "STOP: $*" >&2; exit 1; }
[ "$(id -u)" = 0 ] || die "run with sudo"
SRC=${1:?SOURCE: NVIDIA-Linux-x86_64-620.70.06.run or a folder with the .bin files}
DST="/Library/Application Support/xnu-nvg/firmware/620.70.06"
RUN_SHA=29118e3abd08c07559bcca3d9c76238d039490af0362a2e5bcfcbe7204afd4b1
want() {
  case "$1" in
    gsp_ga10x.bin)    echo 26a32926507e19e8c92911ed6a9b7981c9699c7a10bb78cc76b4f4abcbff84b6;;
    ucodes_ga10x.bin) echo b8f3d94d33cc284da4e0b758f069271818694b2ce8b50769d6a14b46df5d3cbf;;
    gsp_tu10x.bin)    echo 92af243e48c22325568ce24ef2edf5fa257b9bacc10a18fd38342cddeaf83fd8;;
    ucodes_tu10x.bin) echo db482009e834e26e901bfdf1f3428d1ab54b59b645ea9b987d0f6f14f4567a4f;;
  esac
}
TMP=""
trap '[ -n "$TMP" ] && rm -rf "$TMP"' EXIT
if [ -f "$SRC" ]; then
  [ "$(shasum -a 256 "$SRC" | cut -d' ' -f1)" = "$RUN_SHA" ] || die "$SRC is not NVIDIA's 620.70.06 .run"
  TMP=$(mktemp -d /tmp/xnvg-fw.XXXXXX)
  sh "$SRC" --extract-only --target "$TMP/x" >/dev/null 2>&1 || die "could not unpack $SRC"
  FROM=$TMP/x/firmware
else
  FROM=$SRC
fi
[ -d "$FROM" ] || die "no folder $FROM"
mkdir -p "$DST" || die "cannot create $DST"
chown root:wheel "/Library/Application Support/xnu-nvg" "/Library/Application Support/xnu-nvg/firmware" "$DST"
chmod 0755 "/Library/Application Support/xnu-nvg" "/Library/Application Support/xnu-nvg/firmware" "$DST"
n=0
for f in gsp_ga10x.bin ucodes_ga10x.bin gsp_tu10x.bin ucodes_tu10x.bin; do
  [ -f "$FROM/$f" ] || { echo "skip $f: not in $FROM"; continue; }
  [ ! -L "$FROM/$f" ] || die "$FROM/$f is a symbolic link"
  got=$(shasum -a 256 "$FROM/$f" | cut -d' ' -f1)
  [ "$got" = "$(want "$f")" ] || die "$f: sha256 $got is not NVIDIA's 620.70.06 file"
  cp "$FROM/$f" "$DST/$f.tmp" && chown root:wheel "$DST/$f.tmp" && chmod 0644 "$DST/$f.tmp" && mv -f "$DST/$f.tmp" "$DST/$f" \
    || die "copy of $f failed"
  [ "$(shasum -a 256 "$DST/$f" | cut -d' ' -f1)" = "$got" ] || die "$DST/$f differs after the copy"
  echo "ok $f $(stat -f %z "$DST/$f") bytes $got"; n=$((n + 1))
done
for f in gsp_ga10x.bin ucodes_ga10x.bin; do [ -f "$DST/$f" ] || die "$f is required for the RTX 5050 (GB20X) and is missing"; done
echo "firmware installed: $n files in $DST"
