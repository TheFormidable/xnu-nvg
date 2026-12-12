#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# NVGGL in /Library/GPUBundles/NVGGL.bundle, where NVGAccelerator's IOGLBundleName points when root chose it
# (sudo nvga_ctl publish nvgl; back with sudo nvga_ctl publish applegl). Nothing is deleted: what was installed goes to
# /Library/Application Support/xnu-nvg/nvggl-backups/<UTC time>/, and a bundle only reaches OpenGL processes started
# after it is published.
#   sudo gl/gld/nvggl/nvggl_install.sh install [BUNDLE]   default: gl/gld/nvggl/build/NVGGL.bundle
#   sudo gl/gld/nvggl/nvggl_install.sh uninstall
#        gl/gld/nvggl/nvggl_install.sh status
set -euo pipefail
H=$(cd "$(dirname "$0")" && pwd)
T=/Library/GPUBundles/NVGGL.bundle
BK="/Library/Application Support/xnu-nvg/nvggl-backups"
root() { [ "$(id -u)" = 0 ] || { echo "NVGGL_INSTALL NOT_ROOT: sudo"; exit 1; }; }
save() {   # move the installed bundle to a new backup folder
  [ -e "$T" ] || return 0
  local b; b=$BK/$(date -u +%Y%m%dT%H%M%SZ); mkdir -p "$b"; mv "$T" "$b/"; echo "saved in $b"
}
case ${1:-status} in
install)
  root
  S=${2:-$H/build/NVGGL.bundle}
  codesign -v "$S" || { echo "NVGGL_INSTALL FAIL $S: signature"; exit 1; }
  [ "$(lipo -archs "$S/Contents/MacOS/NVGGL")" = x86_64 ] || { echo "NVGGL_INSTALL FAIL not x86_64"; exit 1; }
  mkdir -p /Library/GPUBundles
  rm -rf /Library/GPUBundles/.NVGGL.bundle.new
  ditto "$S" /Library/GPUBundles/.NVGGL.bundle.new
  chown -R root:wheel /Library/GPUBundles/.NVGGL.bundle.new; chmod -R u+rwX,go+rX,go-w /Library/GPUBundles/.NVGGL.bundle.new
  save
  mv /Library/GPUBundles/.NVGGL.bundle.new "$T"
  echo "NVGGL_INSTALL PASS $T ($(shasum -a 256 "$T/Contents/MacOS/NVGGL" | cut -c1-16)); publish: sudo nvga_ctl publish nvgl"
  ;;
uninstall)
  root; save; echo "NVGGL_UNINSTALL PASS (OpenGL back to Apple: sudo nvga_ctl publish applegl)" ;;
status)
  if [ -e "$T" ]; then echo "installed: $T ($(shasum -a 256 "$T/Contents/MacOS/NVGGL" | cut -c1-16))"; else echo "not installed"; fi
  ioreg -r -c NVGAccelerator -d 1 -w 0 2>/dev/null | grep -E '"(nvga-gl|IOGLBundleName)"' || echo "NVGAccelerator: absent"
  ls "$BK" 2>/dev/null | tail -3 | sed 's/^/backup: /' || true ;;
*) echo "usage: $0 install [BUNDLE] | uninstall | status"; exit 2 ;;
esac
