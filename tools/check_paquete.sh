#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# check_paquete.sh: what made reinicio15 fail, checked before installing or rebooting (minutes, no GPU, no sudo).
#   tools/check_paquete.sh --fuente      the checkout (any OS, CI): 1) every script with #! is executable in git
#                                        (reinicio15: 15 scripts left at 644 stopped the install); 2) no script pins
#                                        an NVIDIA version other than driver_versions.DEFAULT_VERSION (reinicio15:
#                                        cuda-toolkit/cuda-llama still took 620.70.06)
#   tools/check_paquete.sh DIR           a tanda or payload (compilar.sh, tanda_final.sh instalar): 3) every file with
#                                        #! in DIR is executable; 4) no binary or plist in DIR carries another
#                                        NVIDIA version than DIR/DRIVER; 5) every kext in DIR resolves all its undefined
#                                        symbols (tools/check_kext_undef.sh; reinicio15: NVGDisplay without
#                                        nvkms_*_pm_from_kapi was dropped by OpenCore, no picture). 5 needs nm, kmutil
#                                        and PlistBuddy (Command Line Tools): without them it is SKIP, not FAIL.
# Prints CHECK lines and ends with "PAQUETE PASS|FAIL"; exit 1 on FAIL.
set -u
X=$(cd "$(dirname "$0")/.." && pwd -P)
fail=0
ok()  { echo "CHECK PASS $*"; }
bad() { echo "CHECK FAIL $*"; fail=1; }
skip(){ echo "CHECK SKIP $*"; }
VRE='620\.[0-9]{2}\.[0-9]{2}'
default_ver() { python3 -I -c 'import sys; sys.path.insert(0, sys.argv[1]); import driver_versions as d; print(d.DEFAULT_VERSION)' "$X" 2>/dev/null; }
shebang() { [ "$(head -c2 "$1" 2>/dev/null)" = '#!' ]; }

fuente() {
  git -C "$X" rev-parse --git-dir >/dev/null 2>&1 || { skip "fuente: $X no es un checkout de git"; return; }
  local f m n=0 lst=""
  # 1) +x. Python modules with #! are run as python3 file.py, so only shell scripts and tools/xnvg count.
  while read -r m f; do
    case $f in k1-results/*) continue;; *.sh|tools/xnvg) ;; *) continue;; esac
    [ "$m" = 100644 ] && shebang "$X/$f" && { n=$((n+1)); lst="$lst $f"; }
  done < <(git -C "$X" ls-files -s | awk '{print $1, $4}')
  [ $n = 0 ] && ok "scripts ejecutables en git" || bad "$n scripts con #! sin +x en git (git update-index --chmod=+x):$lst"
  # 2) pinned versions. A line naming DEFAULT too (case lists of supported versions) is fine; comments are fine.
  local D; D=$(default_ver); [ -n "$D" ] || { bad "no se lee driver_versions.DEFAULT_VERSION"; return; }
  local hits
  hits=$(git -C "$X" ls-files 'tools/*' 'kernel/*' 'native/*' 'metal/*' 'gl/*' \
    | grep -E '\.sh$|^tools/xnvg$' | grep -vE '/test_[^/]*$|/host/|/test/' | while read -r f; do
      grep -nE "$VRE" "$X/$f" | grep -vE '^[0-9]+:[[:space:]]*#' | grep -vF "$D" | sed "s#^#$f:#"; done)
  [ -z "$hits" ] && ok "scripts sin versión de NVIDIA fija distinta de $D" \
    || bad "scripts que fijan otra versión que $D (usar driver_versions.DEFAULT_VERSION o NVG_DRIVER_VERSION):
$hits"
}

paquete() {
  local P; P=$(cd "$1" && pwd -P) || { bad "no existe $1"; return; }
  # 3) +x inside the package
  local f lst="" n=0
  while IFS= read -r -d '' f; do shebang "$f" && [ ! -x "$f" ] && { n=$((n+1)); lst="$lst ${f#"$P"/}"; }
  done < <(find -L "$P" -type f ! -name '*.py' -print0)
  [ $n = 0 ] && ok "scripts del paquete ejecutables" || bad "$n scripts del paquete sin +x:$lst"
  # 4) one NVIDIA version in binaries and plists
  local V=""; [ -f "$P/DRIVER" ] && V=$(tr -d ' \n' < "$P/DRIVER"); [ -f "$P/payload/DRIVER" ] && V=$(tr -d ' \n' < "$P/payload/DRIVER")
  [ -n "$V" ] || V=$(default_ver)
  if [ -z "$V" ]; then skip "versión: sin DRIVER en el paquete ni driver_versions"; else
    local other
    other=$( { find -L "$P" -type f -print | grep -E "$VRE" | grep -vF "$V" | sed 's#^#nombre #';
      grep -RlaE "$VRE" "$P" 2>/dev/null | while IFS= read -r f; do
        shebang "$f" && continue; case $f in (*.md|*.txt|*/SHA256SUMS|*.log) continue;; esac   # (pattern: bash 3.2 inside $( )
        o=$(grep -aoE "$VRE" "$f" | sort -u | grep -vxF "$V" | tr '\n' ' '); [ -n "$o" ] && echo "$o${f#"$P"/}"; done; } | head -20)
    [ -z "$other" ] && ok "todo el paquete es NVIDIA $V" || bad "piezas con otra versión que $V:
$other"
  fi
  # 5) undefined symbols of every kext, against the kexts of the package it declares in OSBundleLibraries
  local k ids libs id pv r prov
  KX=$(find -L "$P" -name '*.kext' -type d -prune ! -path '*/efi-kexts/*' | sort)   # bash 3.2 (macOS): no mapfile/declare -A
  if [ -z "$KX" ]; then   # symlinked nvgrm/nvgdisplay (reinicio15b) are followed; a kext folder with no kext is a FAIL
    for d in nvgrm nvgdisplay nvga nvgfb; do [ -e "$P/$d" ] && { bad "símbolos: $d/ sin ningún .kext"; return; }; done
    skip "símbolos: no hay kexts en el paquete"; return; fi
  if ! command -v nm >/dev/null || ! command -v kmutil >/dev/null || [ ! -x /usr/libexec/PlistBuddy ] \
     || ! nm -u /usr/bin/true >/dev/null 2>&1; then
    skip "símbolos de $(echo "$KX" | wc -l | tr -d ' ') kexts: sin nm/kmutil/PlistBuddy (Command Line Tools); compilar.sh sí lo comprueba"; return
  fi
  ids=$(echo "$KX" | while IFS= read -r k; do echo "$(/usr/libexec/PlistBuddy -c 'Print CFBundleIdentifier' "$k/Contents/Info.plist" 2>/dev/null) $k"; done)
  while IFS= read -r k; do
    [ -f "$k/Contents/Info.plist" ] || continue
    libs=$(/usr/libexec/PlistBuddy -c 'Print OSBundleLibraries' "$k/Contents/Info.plist" 2>/dev/null | sed -nE 's/^[[:space:]]+([^ ]+) = .*/\1/p')
    set --
    for id in $libs; do pv=$(echo "$ids" | awk -v i="$id" '$1==i{sub(/^[^ ]+ /,""); print; exit}'); [ -n "$pv" ] && set -- "$@" "$pv"; done
    r=$(bash "$X/tools/check_kext_undef.sh" "$k" "$@" 2>&1) && ok "${k#"$P"/}: $r" || bad "${k#"$P"/}: $r"
  done <<< "$KX"
}

case "${1:-}" in
  --fuente) fuente;;
  ""|-h|--help) sed -n 3,14p "$0"; exit 2;;
  *) paquete "$1";;
esac
[ $fail = 0 ] && { echo "PAQUETE PASS"; exit 0; }
echo "PAQUETE FAIL: no instales ni reinicies con esto"; exit 1
