#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# NVGMetal package 8: put a self-contained NVGMetal.bundle (make_bundle.sh) in /Library/GPUBundles, take it away, and
# put back what was there before. What leaves /Library/GPUBundles goes to a backup folder that carries its own
# restore.sh. install and uninstall keep the newest 3 backups (NVGMETAL_BACKUPS_KEEP) and delete the older ones: each
# holds a 4.7 GB bundle.
#
#   metal/install/nvgmetal_install.sh check BUNDLE        no root: is BUNDLE installable, and what would install do
#   sudo metal/install/nvgmetal_install.sh install BUNDLE  BUNDLE -> /Library/GPUBundles/NVGMetal.bundle
#   sudo metal/install/nvgmetal_install.sh uninstall       the installed bundle -> a backup
#   sudo metal/install/nvgmetal_install.sh restore [DIR]   back to what DIR saved (default: the last backup)
#   metal/install/nvgmetal_install.sh status               what is installed, and the backups
#   metal/install/nvgmetal_install.sh ws [BUNDLE]          no root: will WindowServer load the installed bundle (or
#                                                          BUNDLE, as if installed) through what NVGAccelerator publishes
#
# Backups: /Library/Application Support/xnu-nvg/nvgmetal-backups/<UTC time>/ with state (bundle|absent), the bundle
# that was in place (if any), tools/ (this script and nvgmetal_bundle.sh) and restore.sh, which runs
#   sudo "<backup>/restore.sh"
# with no checkout needed. LAST names the newest one. A restore first saves what is in place, so it is undoable too.
#
# What this does not do: load anything, touch WindowServer, the IOAccelerator's MetalPluginName (NVGAccelerator
# publishes it: nvga_ctl metal on), kexts, NVRAM, or other bundles in /Library/GPUBundles (the reference driver's NVMTLDriver.bundle
# stays as it is). A process that already loaded NVGMetal keeps the copy it mapped; new processes load the new one.
# Tests: metal/install/test_install.sh (NVGMETAL_INSTALL_TEST_ROOT puts every path under a folder and skips the root
# and owner steps; never set on the Mac).
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
. "$here/nvgmetal_bundle.sh"
ROOT=${NVGMETAL_INSTALL_TEST_ROOT:-}
GPUB=$ROOT/Library/GPUBundles
TARGET=$GPUB/NVGMetal.bundle
BK=$ROOT/Library/Application\ Support/xnu-nvg/nvgmetal-backups

need_root() {
  [ -n "$ROOT" ] && return 0
  [ "$(id -u)" = 0 ] || { echo "NVGMETAL_INSTALL NOT_ROOT: run it with sudo"; exit 1; }
}
own() {   # root:wheel, nobody else may write (what a GPU bundle loaded into WindowServer needs)
  [ -n "$ROOT" ] || chown -R root:wheel "$1"
  chmod -R u+rwX,go+rX,go-w "$1"
}
copy_tree() {   # copy a bundle keeping its signature (ditto keeps extended attributes and modes)
  if [ -n "$ROOT" ]; then cp -R "$1" "$2"
  else ditto --clone "$1" "$2" || { rm -rf "$2"; ditto "$1" "$2"; }; fi   # 29-dic: a restricted backup refuses the clone
}
same_tree() { [ "$(nvgb_tree "$1")" = "$(nvgb_tree "$2")" ]; }
frontal_sha() { [ -f "$1/Contents/MacOS/NVGMetal" ] && nvgb_sha "$1/Contents/MacOS/NVGMetal" | cut -c1-16 || echo none; }

# a new backup folder, with its own tools and restore.sh; prints its path
new_backup() {
  local b
  b=$BK/$(date -u +%Y%m%dT%H%M%SZ)
  while [ -e "$b" ]; do b=$b-1; done
  mkdir -p "$b/tools"
  cp "$here/nvgmetal_install.sh" "$here/nvgmetal_bundle.sh" "$b/tools/"
  cat > "$b/restore.sh" <<EOF
#!/bin/bash
# Puts back in /Library/GPUBundles what was there when this backup was made (see state). sudo "$b/restore.sh"
exec /bin/bash "$b/tools/nvgmetal_install.sh" restore "$b"
EOF
  chmod 755 "$b/restore.sh"
  echo "$b"
}
# move whatever is installed into backup b ("bundle"), or note there was nothing ("absent")
save_current() {
  local b=$1
  if [ -e "$TARGET" ]; then mv "$TARGET" "$b/NVGMetal.bundle"; echo bundle > "$b/state"
  else echo absent > "$b/state"; fi
  echo "$b" > "$BK/LAST"
}
# delete the backups older than the newest KEEP (their names are UTC times, so they sort by age)
KEEP=${NVGMETAL_BACKUPS_KEEP:-3}
prune_backups() {
  local d
  [ -d "$BK" ] || return 0
  case $KEEP in ''|*[!0-9]*|0) return 0 ;; esac
  for d in "$BK"/20*Z*/; do if [ -f "${d}state" ]; then echo "${d%/}"; fi; done | LC_ALL=C sort -r | tail -n +$((KEEP + 1)) |
    while IFS= read -r d; do rm -rf "$d"; done
}
# put staged bundle s in place; on failure put back what backup b holds
swap_in() {
  local s=$1 b=$2
  if ! mv "$s" "$TARGET"; then
    [ -e "$b/NVGMetal.bundle" ] && mv "$b/NVGMetal.bundle" "$TARGET"
    echo "NVGMETAL_INSTALL FAIL could not move the new bundle in place; what was there is back"; exit 1
  fi
}
stage() {   # copy bundle $1 next to the target, owned and checked; prints the staged path
  local s=$GPUB/.NVGMetal.bundle.new
  rm -rf "$s"
  copy_tree "$1" "$s"
  own "$s"
  local probs
  if ! probs=$(nvgb_verify "$s") || ! same_tree "$1" "$s"; then
    rm -rf "$s"; echo "$probs" >&2; echo "NVGMETAL_INSTALL FAIL the copy in $GPUB does not check out; nothing changed" >&2; exit 1
  fi
  echo "$s"
}

# ws: what Metal.framework does with NVGAccelerator's properties, checked step by step. MetalPluginName is a path
# relative to /System/Library/Extensions, without ".bundle"; MetalPluginClassName is the class it instantiates.
WS_NAME=../../../Library/GPUBundles/NVGMetal
WS_CLASS=NVGMTLDevice
ws_fail=0
wsl() { echo "$1  $2"; [ "$1" = FAIL ] && ws_fail=$((ws_fail + 1)); return 0; }
acc_prop() {   # the NVGAccelerator's string property $1, "" if absent
  ioreg -r -c NVGAccelerator -d 1 -w 0 2>/dev/null | sed -n "s/^[[:space:]|]*\"$1\" = \"\(.*\)\"\$/\1/p" | awk 'NR == 1'
}
ws_check() {
  local B=$1 r
  # 1. the name resolves to the place install puts the bundle (and to a real folder, through every link)
  r=$(cd "$ROOT/System/Library/Extensions" 2>/dev/null && cd "$(dirname "$WS_NAME")" 2>/dev/null && pwd -P)/$(basename "$WS_NAME").bundle
  [ "$r" = "$(cd "$GPUB" 2>/dev/null && pwd -P)/NVGMetal.bundle" ] && wsl PASS "MetalPluginName $WS_NAME -> $r" \
    || wsl FAIL "MetalPluginName $WS_NAME resolves to $r, not $TARGET"
  # 2. the bundle itself: checks, principal class and executable, the class in the binary, x86_64, the layouts
  local probs
  if probs=$(nvgb_verify "$B"); then wsl PASS "bundle $B: check"; else wsl FAIL "bundle $B: $(echo "$probs" | head -3 | tr '\n' ' ')"; fi
  # nm's whole output first: with pipefail, grep -q stopping early would kill nm by SIGPIPE (141) on a large binary
  if nvgb_devtools; then
  local syms; syms=$(nm -U "$B/Contents/MacOS/NVGMetal" 2>/dev/null || true)
  grep -q "_OBJC_CLASS_\$_$WS_CLASS\$" <<< "$syms" \
    && wsl PASS "NVGMetal defines $WS_CLASS (nm)" || wsl FAIL "NVGMetal does not define _OBJC_CLASS_\$_$WS_CLASS (nm -U)"
  local a; a=$(lipo -archs "$B/Contents/MacOS/NVGMetal" 2>/dev/null || true)
  [[ " $a " == *" x86_64 "* ]] && wsl PASS "arch $a" || wsl FAIL "arch '$a': WindowServer here is x86_64"
  else wsl INFO "sin Command Line Tools: nm/lipo no se comprueban"; fi
  wsl INFO "variant $(nvgb_variant "$B")"
  # 3. _windowserver reaches it: every folder on the way searchable by others
  local d=$GPUB
  while [ -n "$d" ] && [ "$d" != "$ROOT" ] && [ "$d" != / ]; do
    [ -d "$d" ] && [ -z "$(find "$d" -maxdepth 0 ! -perm -001)" ] || { wsl FAIL "$d is not searchable by other users"; break; }
    d=$(dirname "$d")
  done
  # 4. what NVGAccelerator publishes now (nvga_ctl metal on; nvga_ctl publish nvgmetal)
  local name cls
  name=$(acc_prop MetalPluginName); cls=$(acc_prop MetalPluginClassName)
  if [ -z "$name" ] && [ -z "$cls" ]; then
    wsl INFO "NVGAccelerator publishes no Metal plugin yet (sudo nvga_ctl metal on)"; return 0
  fi
  [ "$name" = "$WS_NAME" ] && [ "$cls" = "$WS_CLASS" ] && wsl PASS "NVGAccelerator publishes MetalPluginName \"$name\", MetalPluginClassName \"$cls\"" \
    || wsl FAIL "NVGAccelerator publishes MetalPluginName \"$name\", MetalPluginClassName \"$cls\" (want \"$WS_NAME\", \"$WS_CLASS\": nvga_ctl publish nvgmetal)"
  return 1
}

cmd=${1:-status}
case $cmd in
check)
  [ $# -eq 2 ] || { echo "usage: $0 check BUNDLE"; exit 2; }
  B=$(cd "$2" && pwd)
  if probs=$(nvgb_verify "$B"); then
    echo "NVGMETAL_CHECK PASS $B $(nvgb_variant "$B") frontal $(frontal_sha "$B") $(du -sk "$B" | awk '{print int($1 / 1024)}') MiB"
  else echo "$probs"; echo "NVGMETAL_CHECK FAIL $B"; exit 1; fi
  if [ -e "$TARGET" ]; then echo "install would replace $TARGET (frontal $(frontal_sha "$TARGET")), saving it in $BK"
  else echo "install would create $TARGET (nothing there now; the backup records that)"; fi
  [ -w "$GPUB" ] 2>/dev/null || [ -n "$ROOT" ] || echo "note: install needs sudo"
  ;;
install)
  [ $# -eq 2 ] || { echo "usage: sudo $0 install BUNDLE"; exit 2; }
  need_root
  B=$(cd "$2" && pwd)
  probs=$(nvgb_verify "$B") || { echo "$probs"; echo "NVGMETAL_INSTALL FAIL $B does not check out; nothing changed"; exit 1; }
  mkdir -p "$GPUB" "$BK"
  s=$(stage "$B")
  # the same bundle again (a retried install): no new backup, so the way back to what was there stays
  if [ -d "$TARGET" ] && same_tree "$s" "$TARGET" && nvgb_verify "$TARGET" > /dev/null; then
    rm -rf "$s"; echo "NVGMETAL_INSTALL PASS $TARGET frontal $(frontal_sha "$TARGET") already installed; nothing changed"; exit 0
  fi
  b=$(new_backup)
  save_current "$b"
  swap_in "$s" "$b"
  prune_backups
  echo "NVGMETAL_INSTALL PASS $TARGET frontal $(frontal_sha "$TARGET"); before: $(cat "$b/state"); undo: sudo \"$b/restore.sh\""
  ;;
uninstall)
  need_root
  [ -e "$TARGET" ] || { echo "NVGMETAL_UNINSTALL nothing installed at $TARGET"; exit 0; }
  mkdir -p "$BK"
  b=$(new_backup)
  save_current "$b"
  prune_backups
  echo "NVGMETAL_UNINSTALL PASS $TARGET removed (kept in $b); undo: sudo \"$b/restore.sh\""
  ;;
restore)
  need_root
  b=${2:-}
  [ -n "$b" ] || b=$(cat "$BK/LAST" 2>/dev/null || true)
  [ -n "$b" ] && [ -f "$b/state" ] || { echo "NVGMETAL_RESTORE FAIL no backup (${b:-none})"; exit 1; }
  st=$(cat "$b/state")
  case $st in bundle) [ -d "$b/NVGMetal.bundle" ] || { echo "NVGMETAL_RESTORE FAIL $b has no NVGMetal.bundle"; exit 1; } ;;
              absent) ;;
              *) echo "NVGMETAL_RESTORE FAIL $b/state: $st"; exit 1 ;; esac
  mkdir -p "$GPUB"
  # the backup stays as it is (it can be restored again); a copy of it goes in place
  s=
  [ "$st" = bundle ] && s=$(stage "$b/NVGMetal.bundle")
  now=$(new_backup)
  save_current "$now"
  [ -n "$s" ] && swap_in "$s" "$now"
  echo "NVGMETAL_RESTORE PASS $TARGET is now: $( [ "$st" = bundle ] && echo "frontal $(frontal_sha "$TARGET")" || echo absent ) (from $b); what was in place before: $(cat "$now/state"), undo: sudo \"$now/restore.sh\""
  ;;
ws)
  B=${2:-$TARGET}
  [ -d "$B" ] || { echo "NVGMETAL_WS FAIL nothing at $B (install it, or name a bundle)"; exit 1; }
  B=$(cd "$B" && pwd)
  [ "$B" = "$(cd "$TARGET" 2>/dev/null && pwd)" ] || wsl INFO "checking $B as if it were $TARGET"
  if ws_check "$B"; then published=0; else published=1; fi
  if [ $ws_fail -ne 0 ]; then echo "NVGMETAL_WS FAIL $ws_fail"; exit 1; fi
  if [ $published = 1 ] && [ "$B" = "$(cd "$TARGET" 2>/dev/null && pwd)" ]; then echo "NVGMETAL_WS PASS: WindowServer loads it at its next start (relogin)"
  elif [ $published = 1 ]; then echo "NVGMETAL_WS READY: NVGAccelerator publishes NVGMetal; install $B for WindowServer to load it"
  elif [ "$B" = "$(cd "$TARGET" 2>/dev/null && pwd)" ]; then echo "NVGMETAL_WS READY: the bundle is in place; WindowServer loads it once NVGAccelerator publishes it and WindowServer restarts"
  else echo "NVGMETAL_WS READY: $B is loadable once installed and NVGAccelerator publishes it; nothing installed is checked"; fi
  ;;
status)
  if [ -e "$TARGET" ]; then
    echo "installed $TARGET frontal $(frontal_sha "$TARGET"), $(nvgb_variant "$TARGET")"
    [ -f "$TARGET/Contents/Resources/nvgmetal-install.txt" ] && sed 's/^/  /' "$TARGET/Contents/Resources/nvgmetal-install.txt"
    if probs=$(nvgb_verify "$TARGET"); then echo "  check: PASS"; else echo "$probs" | sed 's/^/  /'; fi
  else echo "nothing installed at $TARGET"; fi
  if [ -d "$BK" ]; then
    echo "backups ($BK), last: $(cat "$BK/LAST" 2>/dev/null || echo none)"
    for d in "$BK"/*/; do [ -f "$d/state" ] && echo "  $(basename "$d") $(cat "$d/state") frontal $(frontal_sha "${d%/}/NVGMetal.bundle")"; done
  fi
  ;;
*) echo "usage: $0 check BUNDLE | install BUNDLE | uninstall | restore [BACKUP] | status | ws [BUNDLE]"; exit 2 ;;
esac
