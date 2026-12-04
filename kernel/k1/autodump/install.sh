#!/bin/bash
# K1 (D-K29): install | remove | status the K1 snapshot daemon (k1-autodump.sh). Needs sudo for install and remove.
# The daemon does nothing on a boot without xnvg=1; on a K1 boot it writes /Users/Shared/xnvg-k1dump/<boot time>/
# at 45 s, 120 s and 300 s of uptime. Read-only: no GPU open, no kext load, no NVRAM, no stick.
set -eu
PATH=/usr/bin:/bin:/usr/sbin:/sbin
H=$(cd "$(dirname "$0")" && pwd)
D="/Library/Application Support/xnu-nvg/k1dump"
P=/Library/LaunchDaemons/com.theformidable.xnvg.k1dump.plist
case "${1:-status}" in
install)
  [ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
  plutil -lint "$H/com.theformidable.xnvg.k1dump.plist" >/dev/null
  bash -n "$H/k1-autodump.sh"
  mkdir -p "$D"
  install -m 755 -o root -g wheel "$H/k1-autodump.sh" "$D/k1-autodump.sh"
  install -m 644 -o root -g wheel "$H/com.theformidable.xnvg.k1dump.plist" "$P"
  launchctl bootout system "$P" 2>/dev/null || true
  launchctl bootstrap system "$P"
  echo "RESULT installed: runs at every boot, acts only with xnvg=1 (this boot: exits at once)";;
remove)
  [ "$(id -u)" = 0 ] || { echo "run with sudo"; exit 1; }
  launchctl bootout system "$P" 2>/dev/null || true
  rm -f "$P"; rm -rf "$D"
  echo "RESULT removed (snapshots in /Users/Shared/xnvg-k1dump are kept)";;
status)
  ls -l "$P" "$D/k1-autodump.sh" 2>&1; ls -1 /Users/Shared/xnvg-k1dump 2>/dev/null | tail -5;;
*) echo "usage: install.sh install|remove|status"; exit 2;;
esac
