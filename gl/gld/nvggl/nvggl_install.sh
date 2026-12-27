#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# NVGGL in /Library/GPUBundles/NVGGL.bundle, where NVGAccelerator's IOGLBundleName points when root chose it
# (sudo nvga_ctl publish nvgl; back with sudo nvga_ctl publish applegl). Nothing is deleted: what was installed goes to
# /Library/Application Support/xnu-nvg/nvggl-backups/<UTC time>/, and a bundle only reaches OpenGL processes started
# after it is published.
#   sudo gl/gld/nvggl/nvggl_install.sh install [BUNDLE]   default: gl/gld/nvggl/build/NVGGL.bundle
#   sudo gl/gld/nvggl/nvggl_install.sh uninstall
#   sudo gl/gld/nvggl/nvggl_install.sh apps [LINE ...]   overrides only: NVIDIA's GL already serves every app, system
#        processes (/System/Library, /usr, ...) excepted. "-NAME": NAME keeps Apple's GL; "NAME [present] [DYLIB]":
#        NAME gets NVIDIA's GL even if it is a system process, from DYLIB if named (a dev build); "*off": nobody.
#        No LINE: no overrides.
#   sudo gl/gld/nvggl/nvggl_install.sh boot on|off   publish NVGGL at every boot (a LaunchDaemon that runs
#        nvggl_publish nvgl once NVGAccelerator is up; install turns it on, uninstall off). Without it a reboot leaves
#        every app on Apple's GL until someone runs nvggl_publish nvgl.
#        gl/gld/nvggl/nvggl_install.sh status
set -euo pipefail
H=$(cd "$(dirname "$0")" && pwd)
T=/Library/GPUBundles/NVGGL.bundle
# The OpenGL loader opens /System/Library/Extensions/<name>.bundle/Contents/MacOS/<name>: with the relative name NVGA
# publishes (../../../Library/GPUBundles/NVGGL) the second <name> resolves from Contents/MacOS, i.e. to
# /Library/GPUBundles/Library/GPUBundles/NVGGL. The executable is also put there, signed on its own.
X=/Library/GPUBundles/Library/GPUBundles/NVGGL
APPS=$X.apps                                   # nvggl.c: optional overrides, one per line
NV=/Library/GPUBundles/Library/GPUBundles/libnvggl_nv.dylib       # the NVIDIA takeover (nvggl_nvidia.c)
FAC=/Library/GPUBundles/Library/GPUBundles/libnvg_vulkan.dylib   # NGI (in libnvggl_nv) opens the facade next to itself
BK="/Library/Application Support/xnu-nvg/nvggl-backups"
PUB="/Library/Application Support/xnu-nvg/nvggl_publish"
LBL=com.theformidable.xnu-nvg.nvggl-publish
PL=/Library/LaunchDaemons/$LBL.plist
root() { [ "$(id -u)" = 0 ] || { echo "NVGGL_INSTALL NOT_ROOT: sudo"; exit 1; }; }
save() {   # move the installed bundle (and the loader-path copy) to a new backup folder
  [ -e "$T" ] || [ -e "$X" ] || return 0
  local b; b=$BK/$(date -u +%Y%m%dT%H%M%SZ); mkdir -p "$b"
  [ -e "$T" ] && mv "$T" "$b/"
  [ -e "$X" ] && mv "$X" "$b/NVGGL.loader-path"
  echo "saved in $b"
}
keep_sig() {  # keep a real signature (B2: tools/install/b2_sign_extra.sh); sign ad hoc only what has none or is ad hoc
  codesign -dvv "$1" 2>&1 | grep -q '^Authority=' || codesign -s - --force "$1" > /dev/null
}
boot_on() {   # $1: the nvggl_publish to install
  [ -x "$1" ] || { echo "NVGGL_BOOT FAIL $1 missing (build_nvggl_macos.sh)"; return 1; }
  mkdir -p "$(dirname "$PUB")"; cp "$1" "$PUB"; keep_sig "$PUB"; chown root:wheel "$PUB"; chmod 755 "$PUB"
  cat > "$PL" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
  <key>Label</key><string>$LBL</string>
  <key>ProgramArguments</key><array><string>/bin/sh</string><string>-c</string>
    <string>i=0; while [ \$i -lt 90 ]; do "$PUB" nvgl &amp;&amp; exit 0; i=\$((i+1)); sleep 2; done; exit 1</string></array>
  <key>RunAtLoad</key><true/>
  <key>StandardOutPath</key><string>/var/log/xnu-nvg-nvggl-publish.log</string>
  <key>StandardErrorPath</key><string>/var/log/xnu-nvg-nvggl-publish.log</string>
</dict></plist>
PLIST
  chown root:wheel "$PL"; chmod 644 "$PL"; plutil -lint "$PL" > /dev/null || { echo "NVGGL_BOOT FAIL plist"; return 1; }
  launchctl bootout system/$LBL 2> /dev/null || true
  launchctl bootstrap system "$PL" && echo "NVGGL_BOOT on: NVGGL published at every boot ($PL)"
}
boot_off() {
  launchctl bootout system/$LBL 2> /dev/null || true
  rm -f "$PL" "$PUB"; echo "NVGGL_BOOT off: a reboot leaves Apple's GL"
}
case ${1:-status} in
install)
  root
  S=${2:-$H/build/NVGGL.bundle}
  codesign -v "$S" || { echo "NVGGL_INSTALL FAIL $S: signature"; exit 1; }
  file -b "$S/Contents/MacOS/NVGGL" | grep -q '^Mach-O 64-bit.*x86_64' || { echo "NVGGL_INSTALL FAIL not x86_64"; exit 1; }
  mkdir -p /Library/GPUBundles
  rm -rf /Library/GPUBundles/.NVGGL.bundle.new
  ditto "$S" /Library/GPUBundles/.NVGGL.bundle.new
  chown -R root:wheel /Library/GPUBundles/.NVGGL.bundle.new; chmod -R u+rwX,go+rX,go-w /Library/GPUBundles/.NVGGL.bundle.new
  save
  mv /Library/GPUBundles/.NVGGL.bundle.new "$T"
  mkdir -p "$(dirname "$X")"; chmod 755 /Library/GPUBundles/Library /Library/GPUBundles/Library/GPUBundles
  L=$(dirname "$S")/NVGGL.loader   # B2: the executable signed on its own (a bundle's signature is not valid outside it)
  if [ -f "$L" ] && codesign -dvv "$L" 2>&1 | grep -q '^Authority='; then cp "$L" "$X"
  else cp "$T/Contents/MacOS/NVGGL" "$X"; codesign -s - --force "$X" > /dev/null; fi
  chown root:wheel "$X"; chmod 755 "$X"
  ln -sfn /Library/GPUBundles/NVGMetal.bundle/Contents/MacOS/libnvg_vulkan.dylib "$FAC"
  D=$(dirname "$S")/libnvggl_nv.dylib
  [ -f "$D" ] && { cp "$D" "$NV"; keep_sig "$NV"; chown root:wheel "$NV"; chmod 755 "$NV"; }
  echo "NVGGL_INSTALL PASS $T ($(shasum -a 256 "$T/Contents/MacOS/NVGGL" | cut -c1-16))"
  boot_on "$(dirname "$S")/nvggl_publish" || echo "NVGGL_BOOT not set: sudo $0 boot on"
  ;;
boot)
  root
  case ${2:-} in on) boot_on "$H/build/nvggl_publish" ;; off) boot_off ;; *) echo "usage: $0 boot on|off"; exit 2 ;; esac ;;
apps)
  root; shift
  if [ $# -eq 0 ] || [ -z "$*" ]; then rm -f "$APPS"; echo "NVGGL_APPS no overrides (NVIDIA's GL for every app, system processes excepted)"
  else printf '%s\n' "$@" > "$APPS"; chown root:wheel "$APPS"; chmod 644 "$APPS"; echo "NVGGL_APPS $(tr '\n' ';' < "$APPS")"; fi ;;
uninstall)
  root; boot_off; rm -f "$APPS" "$FAC" "$NV"; save; echo "NVGGL_UNINSTALL PASS (OpenGL back to Apple: sudo nvga_ctl publish applegl)" ;;
check)   # NVGGL_CHECK: signatures of a build dir's NVGGL (no root): strict verify, and who signed each file
  S=${2:-$H/build/NVGGL.bundle}; G=$(dirname "$S"); bad=0; out=""
  for f in "$S" "$G/NVGGL.loader" "$G/libnvggl_nv.dylib" "$G/nvggl_publish"; do
    [ -e "$f" ] || continue
    codesign --verify --deep --strict "$f" 2> /dev/null || { bad=1; out="$out $(basename "$f")=BAD"; continue; }
    a=$(codesign -dvv "$f" 2>&1 | sed -n 's/^Authority=//p' | tail -1); out="$out $(basename "$f")=${a:-adhoc}"
  done
  [ $bad = 0 ] && echo "NVGGL_CHECK PASS$out" || { echo "NVGGL_CHECK FAIL$out"; exit 1; } ;;
status)
  if [ -e "$APPS" ]; then echo "NVIDIA GL: every app, overrides: $(tr '\n' ';' < "$APPS")"; else echo "NVIDIA GL: every app (no overrides)"; fi
  [ -e "$X" ] && echo "loader path: $X ($(shasum -a 256 "$X" | cut -c1-16))"
  if [ -e "$T" ]; then echo "installed: $T ($(shasum -a 256 "$T/Contents/MacOS/NVGGL" | cut -c1-16))"; else echo "not installed"; fi
  if [ -e "$PL" ]; then echo "at boot: NVGGL published ($PL)"; else echo "at boot: Apple's GL (boot off)"; fi
  ioreg -r -c NVGAccelerator -d 1 -w 0 2>/dev/null | grep -E '"(nvga-gl|IOGLBundleName)"' || echo "NVGAccelerator: absent"
  ls "$BK" 2>/dev/null | tail -3 | sed 's/^/backup: /' || true ;;
*) echo "usage: $0 install [BUNDLE] | apps [\"-NAME\" | \"NAME [present] [DYLIB]\" | \"*off\" ...] | boot on|off | uninstall | status"; exit 2 ;;
esac
