#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# nvgmetal_safari.sh install|remove|status   (sudo; OPT-IN, experimental: not run by any installer by default)
#
# WebGL/WebGPU in Safari. Its GPU process (com.apple.WebKit.GPU) reads /Library/GPUBundles but may not map code from it:
# the kernel logs "deny(1) file-map-executable /Library/GPUBundles/NVGMetal.bundle/Contents/MacOS/NVGMetal" and Metal
# has no device there (K1 14-dic, ~/xnu-nvg-work/webgl). Its profile (GPUProcess.sb, OS cryptex) allows mapping code
# from /System/Volumes/Preboot/Cryptexes/OS/usr/lib, and dyld already tries the cryptex path
# /System/Volumes/Preboot/Cryptexes/Incoming/OS/Library/GPUBundles/NVGMetal.bundle before /Library/GPUBundles.
# So: a copy of the installed bundle goes to Cryptexes/OS/usr/lib/xnu-nvg/, and that cryptex path becomes a symlink to
# it. The sandbox judges the resolved path, which it allows. Nothing of WebKit, its profile or the sealed system
# volume changes; /Library/GPUBundles stays as nvgmetal_install.sh left it. If macOS empties Incoming, every process
# simply loads /Library/GPUBundles again. Needs Filesystem Protections off (the Preboot cryptex folders are restricted).
# After each "nvgmetal_install.sh install" run "install" again (status says STALE when the copy differs).
# NOT VERIFIED and parked (Isaac 25-dic): on 24H241 every folder the GPU process may map code from ({OS,Incoming/OS}/usr/lib,
# System/Library/(Private)Frameworks of the cryptexes) is restricted and answers "Read-only file system" even with
# Filesystem Protections off (K1 14-dic, reinicio27 25-dic), and /Library/GPUBundles has only file-read*: install fails
# and changes nothing. Safari keeps Apple's WebGL; Brave and Firefox use NVGMetal.
set -u
PATH=/usr/bin:/bin:/usr/sbin:/sbin; export PATH
ROOT=${NVGMETAL_SAFARI_TEST_ROOT:-}
SRC=$ROOT/Library/GPUBundles/NVGMetal.bundle
PB=$ROOT/System/Volumes/Preboot/Cryptexes
COPY_DIR=$PB/OS/usr/lib/xnu-nvg
COPY=$COPY_DIR/NVGMetal.bundle
LINK_DIR=$PB/Incoming/OS/Library/GPUBundles
LINK=$LINK_DIR/NVGMetal.bundle
MARK=$COPY_DIR/.nvgmetal-safari
PBVOL=$ROOT/System/Volumes/Preboot
REMOUNTED=
# Preboot is mounted read-only (K1 14-dic: "Read-only file system"): it is not the sealed volume, so it is mounted
# writable for the change and read-only again after it
writable() {
  [ "$ROOT" ] && return 0
  touch "$PB/.nvg-w" 2>/dev/null && { rm -f "$PB/.nvg-w"; return 0; }
  mount -uw "$PBVOL" 2>/dev/null && REMOUNTED=1 && touch "$PB/.nvg-w" 2>/dev/null && { rm -f "$PB/.nvg-w"; return 0; }
  return 1
}
readonly_again() { [ "$REMOUNTED" ] && mount -ur "$PBVOL" 2>/dev/null; return 0; }
trap readonly_again EXIT
sha() { shasum -a 256 "$1/Contents/MacOS/NVGMetal" 2>/dev/null | cut -c1-16; }

case ${1:-status} in
status)
  if [ ! -f "$MARK" ]; then echo "NVGMETAL_SAFARI off"; exit 0; fi
  [ -L "$LINK" ] && [ "$(readlink "$LINK")" = "$COPY" ] || { echo "NVGMETAL_SAFARI BROKEN link $LINK missing (macOS emptied Incoming?): run install"; exit 1; }
  if [ "$(sha "$SRC")" = "$(sha "$COPY")" ]; then echo "NVGMETAL_SAFARI on $(sha "$COPY")"; else echo "NVGMETAL_SAFARI STALE copy $(sha "$COPY") installed $(sha "$SRC"): run install"; fi ;;
install)
  [ "$ROOT" ] || [ "$(id -u)" = 0 ] || { echo "usage: sudo $0 install"; exit 2; }
  [ -f "$SRC/Contents/MacOS/NVGMetal" ] || { echo "NVGMETAL_SAFARI FAIL $SRC not installed; nothing changed"; exit 1; }
  [ -d "$PB/OS/usr/lib" ] && [ -d "$PB/Incoming/OS" ] || { echo "NVGMETAL_SAFARI FAIL no OS cryptex in Preboot; nothing changed"; exit 1; }
  if [ -e "$LINK" ] && ! [ -L "$LINK" ]; then echo "NVGMETAL_SAFARI FAIL $LINK exists and is not ours; nothing changed"; exit 1; fi
  writable && mkdir -p "$COPY_DIR" || { echo "NVGMETAL_SAFARI FAIL Preboot refuses writes even after mount -uw (Filesystem Protections on?); nothing changed"; exit 1; }
  rm -rf "$COPY.new"
  ditto "$SRC" "$COPY.new" || { rm -rf "$COPY.new"; echo "NVGMETAL_SAFARI FAIL copy"; exit 1; }
  [ "$ROOT" ] || { chown -R root:wheel "$COPY.new"; chmod -R go-w,a+rX "$COPY.new"; }
  rm -rf "$COPY"; mv "$COPY.new" "$COPY"
  mkdir -p "$LINK_DIR" && ln -sfn "$COPY" "$LINK" || { echo "NVGMETAL_SAFARI FAIL link"; exit 1; }
  echo "$(sha "$COPY")" > "$MARK"
  echo "NVGMETAL_SAFARI PASS $LINK -> $COPY ($(sha "$COPY")); quit Safari and open it again; undo: sudo $0 remove" ;;
remove)
  [ -f "$MARK" ] || { echo "NVGMETAL_SAFARI none installed"; exit 0; }
  writable || { echo "NVGMETAL_SAFARI FAIL Preboot refuses writes; nothing changed"; exit 1; }
  [ -L "$LINK" ] && rm -f "$LINK"
  rmdir "$LINK_DIR" "$PB/Incoming/OS/Library" 2>/dev/null
  rm -rf "$COPY"; rm -f "$MARK"; rmdir "$COPY_DIR" 2>/dev/null
  echo "NVGMETAL_SAFARI removed" ;;
*) echo "usage: sudo $0 install|remove|status"; exit 2 ;;
esac
