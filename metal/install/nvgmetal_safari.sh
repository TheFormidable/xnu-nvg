#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# nvgmetal_safari.sh install|remove|status|boot   (sudo; OPT-IN, experimental: not run by any installer by default)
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
# macOS restores the OS cryptex at boot (reinicio27: copy and link gone after the restart), so "install" also leaves a
# LaunchDaemon that runs "boot" at each start: the same copy and link again, logged to /Library/Logs/xnvg-safari.log.
# "remove" takes the daemon away too.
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
JOB=com.theformidable.xnu-nvg.safari
PLIST=${NVGMETAL_SAFARI_PLIST:-$ROOT/Library/LaunchDaemons/$JOB.plist}
KEEP=${NVGMETAL_SAFARI_KEEP:-"$ROOT/Library/Application Support/xnu-nvg/safari"}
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

# the copy and the link (install and boot)
apply() {
  [ -f "$SRC/Contents/MacOS/NVGMetal" ] || { echo "NVGMETAL_SAFARI FAIL $SRC not installed; nothing changed"; return 1; }
  [ -d "$PB/OS/usr/lib" ] && [ -d "$PB/Incoming/OS" ] || { echo "NVGMETAL_SAFARI FAIL no OS cryptex in Preboot; nothing changed"; return 1; }
  if [ -e "$LINK" ] && ! [ -L "$LINK" ]; then echo "NVGMETAL_SAFARI FAIL $LINK exists and is not ours; nothing changed"; return 1; fi
  writable && mkdir -p "$COPY_DIR" || { echo "NVGMETAL_SAFARI FAIL Preboot refuses writes even after mount -uw (Filesystem Protections on?); nothing changed"; return 1; }
  rm -rf "$COPY.new"
  ditto "$SRC" "$COPY.new" || { rm -rf "$COPY.new"; echo "NVGMETAL_SAFARI FAIL copy"; return 1; }
  [ "$ROOT" ] || { chown -R root:wheel "$COPY.new"; chmod -R go-w,a+rX "$COPY.new"; }
  rm -rf "$COPY"; mv "$COPY.new" "$COPY"
  mkdir -p "$LINK_DIR" && ln -sfn "$COPY" "$LINK" || { echo "NVGMETAL_SAFARI FAIL link"; return 1; }
  echo "$(sha "$COPY")" > "$MARK"
}
# what the copy was tested on: the system build (the OS cryptex follows it, rapid security responses included) and Safari
versions() {
  if [ "${NVGMETAL_SAFARI_TEST_VERSIONS:-}" ]; then echo "$NVGMETAL_SAFARI_TEST_VERSIONS"; return; fi
  echo "build=$(sw_vers -buildVersion 2>/dev/null) extra=$(sw_vers -productVersionExtra 2>/dev/null) safari=$(defaults read /Applications/Safari.app/Contents/Info CFBundleVersion 2>/dev/null)"
}
# the LaunchDaemon that makes them again at each boot (as tools/install/nvg-audio.sh): this script, kept outside Preboot
persist() {
  # root's own copy (never the clone the user can write to), and what it was installed against
  mkdir -p "$KEEP" "$(dirname "$PLIST")" && install -m 755 "$0" "$KEEP/nvgmetal_safari.sh" && versions > "$KEEP/probado" || return 1
  [ "$ROOT" ] || { chown -R root:wheel "$KEEP"; chmod 755 "$KEEP"; chmod 644 "$KEEP/probado"; }
  cat > "$PLIST" <<PL || return 1
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>Label</key><string>$JOB</string>
<key>ProgramArguments</key><array><string>/bin/bash</string><string>$KEEP/nvgmetal_safari.sh</string><string>boot</string></array>
<key>RunAtLoad</key><true/>
<key>StandardOutPath</key><string>/Library/Logs/xnvg-safari.log</string>
<key>StandardErrorPath</key><string>/Library/Logs/xnvg-safari.log</string>
</dict></plist>
PL
  chmod 644 "$PLIST"
}

case ${1:-status} in
status)
  if [ ! -f "$MARK" ]; then
    if [ -f "$PLIST" ]; then echo "NVGMETAL_SAFARI BROKEN copy missing, boot daemon $JOB present (see /Library/Logs/xnvg-safari.log): run sudo $0 boot"; exit 1; fi
    echo "NVGMETAL_SAFARI off"; exit 0; fi
  [ -f "$PLIST" ] || echo "NVGMETAL_SAFARI note: no boot daemon ($PLIST): the copy will not come back after a restart; run install"
  [ -L "$LINK" ] && [ "$(readlink "$LINK")" = "$COPY" ] || { echo "NVGMETAL_SAFARI BROKEN link $LINK missing (macOS emptied Incoming?): run install"; exit 1; }
  if [ "$(sha "$SRC")" = "$(sha "$COPY")" ]; then echo "NVGMETAL_SAFARI on $(sha "$COPY")"; else echo "NVGMETAL_SAFARI STALE copy $(sha "$COPY") installed $(sha "$SRC"): run install"; fi ;;
install)
  [ "$ROOT" ] || [ "$(id -u)" = 0 ] || { echo "usage: sudo $0 install"; exit 2; }
  apply || exit 1
  persist || { echo "NVGMETAL_SAFARI FAIL the boot daemon ($PLIST): the copy is there now but will not come back after a restart"; exit 1; }
  echo "NVGMETAL_SAFARI PASS $LINK -> $COPY ($(sha "$COPY")); quit Safari and open it again"
  echo "NVGMETAL_SAFARI leaves a LaunchDaemon, $PLIST: at each boot it makes the copy again while the system build and Safari stay $(versions | tr ' ' ','); log /Library/Logs/xnvg-safari.log"
  echo "NVGMETAL_SAFARI to take it all away (daemon and copy): sudo $0 remove" ;;
boot)
  # launchd, once at each start (no KeepAlive): on any failure it only logs and leaves; nothing waits on it
  t=$(date '+%F %T')
  now=$(versions); was=$(cat "$KEEP/probado" 2>/dev/null)
  [ "$now" = "$was" ] || { echo "$t NVGMETAL_SAFARI skip: system or Safari changed since install ($was -> $now): run sudo $0 install again"; exit 0; }
  [ -f "$SRC/Contents/MacOS/NVGMetal" ] || { echo "$t NVGMETAL_SAFARI skip: $SRC not installed"; exit 0; }
  [ -d "$PB/OS/usr/lib" ] || { echo "$t NVGMETAL_SAFARI skip: no OS cryptex in Preboot yet"; exit 0; }
  if [ -f "$MARK" ] && [ "$(sha "$SRC")" = "$(sha "$COPY")" ] && [ -L "$LINK" ] && [ "$(readlink "$LINK")" = "$COPY" ]; then
    echo "$t NVGMETAL_SAFARI on $(sha "$COPY") (already there)"; exit 0; fi
  if apply; then echo "$t NVGMETAL_SAFARI on $(sha "$COPY")"; else echo "$t NVGMETAL_SAFARI boot FAIL (above); Safari uses Apple's software path until the next install"; fi
  exit 0 ;;
remove)
  had=; [ -f "$PLIST" ] || [ -d "$KEEP" ] && had=1
  rm -f "$PLIST"; rm -rf "$KEEP"
  [ -f "$MARK" ] || { if [ "$had" ]; then echo "NVGMETAL_SAFARI removed (boot daemon)"; else echo "NVGMETAL_SAFARI none installed"; fi; exit 0; }
  writable || { echo "NVGMETAL_SAFARI FAIL Preboot refuses writes; nothing changed"; exit 1; }
  [ -L "$LINK" ] && rm -f "$LINK"
  rmdir "$LINK_DIR" "$PB/Incoming/OS/Library" 2>/dev/null
  rm -rf "$COPY"; rm -f "$MARK"; rmdir "$COPY_DIR" 2>/dev/null
  echo "NVGMETAL_SAFARI removed" ;;
*) echo "usage: sudo $0 install|remove|status|boot"; exit 2 ;;
esac
