# SPDX-License-Identifier: GPL-3.0-only
# NVGMetal package 8 (installation): what a self-contained NVGMetal.bundle is, and how it is checked. Sourced by
# make_bundle.sh and nvgmetal_install.sh (bash). Nothing here needs root or changes anything.
#
# Layout of the installed bundle (/Library/GPUBundles/NVGMetal.bundle), no symbolic link anywhere:
#   Contents/Info.plist                      CFBundleExecutable NVGMetal, NSPrincipalClass NVGMTLDevice
#   Contents/MacOS/NVGMetal                  the frontal (build_macos.sh)
#   Contents/MacOS/libnvg_vulkan.dylib       the runtime's facade: NGI opens it next to NVGMetal (nvg_ngi.c facade_path)
#   Contents/MacOS/libnvg_abi.dylib          ...its bridge runtimes, by @loader_path (nvg_loader.c load)
#   Contents/MacOS/libnvg_tls.dylib
#   Contents/MacOS/libnvg_nvml.dylib         xnu-nvg's NVML (optional module 37), when the runtime was built with it
#   Contents/MacOS/nvg-closure-<drv>.manifest      the reviewed link manifest of the vendor closure (nvg_loader.c locate)
#   Contents/MacOS/nvg-optional-*.manifest         the optional modules' manifests
#   Contents/vendor-local/<drv>/...          NVIDIA's ELF closure: the facade's ../vendor-local/<drv> (nvg_loader.c locate)
#   Contents/Resources/...                   templates, dp-templates, compute-layout (build_macos.sh)
#   Contents/Resources/nvgmetal-install.txt  what was packed: source paths, driver, sha256 of the frontal and the facade
#
# Tools (macOS): otool, codesign, shasum. A test (metal/install/test_install.sh) puts shims for them first in PATH.

NVGB_FACADE="libnvg_vulkan.dylib libnvg_abi.dylib libnvg_tls.dylib"   # required next to NVGMetal
NVGB_FACADE_OPTIONAL="libnvg_nvml.dylib"
# metal/frontal/compute-layout and graphics-layout (build_macos.sh copies them into Resources)
NVGB_LAYOUTS="compute-layout/rules.txt compute-layout/layout.txt graphics-layout/rules.txt graphics-layout/vertex.txt graphics-layout/fragment.txt"
# what a validation install adds (make_bundle.sh --validation), and where its ids come from
nvgb_variant() { [ -f "$1/Contents/Resources/probe-claims.txt" ] && echo "validation ($(tr '\n' ' ' < "$1/Contents/Resources/probe-claims.txt" | sed 's/ $//'))" || echo normal; }

# true when nm/otool/lipo really run (a test's shims in PATH count); without the CLT, macOS only ships stubs
nvgb_devtools() { case $(command -v otool) in /usr/bin/otool) xcode-select -p >/dev/null 2>&1;; '') return 1;; esac; }
nvgb_sha() { shasum -a 256 "$1" | awk '{print $1}'; }

# the driver version a closure manifest names (its "NVGM 1 <driver> <modules>" line)
nvgb_driver() { awk '$1 == "NVGM" { print $3; exit }' "$1"; }

# "sha  relative-path" of every regular file under DIR, sorted (two trees are equal when these lists are)
nvgb_tree() {
  (cd "$1" && find . -type f ! -path './Contents/_CodeSignature/*' -print | LC_ALL=C sort | while IFS= read -r f; do
     printf '%s  %s\n' "$(nvgb_sha "$f")" "$f"; done)
}

# the manifest's own digest: sha256 of every line before "END <hex>" equals <hex> (what nvg_loader.c checks)
nvgb_manifest_ok() {
  local m=$1 want got
  want=$(awk '$1 == "END" { print $2; exit }' "$m")
  [ -n "$want" ] || return 1
  got=$(awk '$1 == "END" { exit } { print }' "$m" | shasum -a 256 | awk '{print $1}')
  [ "$got" = "$want" ]
}

# Problems of bundle B, one line each on stdout ("NVGB_BAD <what>"); returns the number of problems (0: good).
nvgb_verify() {
  local B=$1 n=0 f
  bad() { echo "NVGB_BAD $*"; n=$((n + 1)); }
  [ -d "$B/Contents" ] || { echo "NVGB_BAD not a bundle: $B"; return 1; }
  local M=$B/Contents/MacOS
  # 1. the plist Metal reads
  if [ -f "$B/Contents/Info.plist" ]; then
    grep -q '<string>NVGMTLDevice</string>' "$B/Contents/Info.plist" || bad "Info.plist: NSPrincipalClass is not NVGMTLDevice"
    grep -q '<string>NVGMetal</string>' "$B/Contents/Info.plist" || bad "Info.plist: CFBundleExecutable is not NVGMetal"
  else bad "no Contents/Info.plist"; fi
  # 2. self-contained: no link may point out of the bundle (or anywhere)
  local links
  links=$(find "$B" -type l -print)
  [ -z "$links" ] || bad "symbolic links: $(echo "$links" | tr '\n' ' ')"
  # 2b. every process that asks Metal for the device reads it: nothing private, nothing writable by others
  local priv
  priv=$( { find "$B" -type f ! -perm -004 -print; find "$B" -type d ! -perm -005 -print; find "$B" -perm -002 -print; } | head -5)
  [ -z "$priv" ] || bad "not readable by every process, or writable by others: $(echo "$priv" | tr '\n' ' ')"
  # 3. the frontal, the facade and the closure manifest; the layouts without which it refuses compute and render
  [ -f "$M/NVGMetal" ] || bad "no Contents/MacOS/NVGMetal"
  for f in $NVGB_LAYOUTS; do [ -s "$B/Contents/Resources/$f" ] || bad "no Contents/Resources/$f"; done
  # 3b. a validation install's probe claims: ids only (NVGMTLCaps.m reads every word as an id)
  if [ -e "$B/Contents/Resources/probe-claims.txt" ]; then
    grep -qvE '^[A-Z0-9_]+$' "$B/Contents/Resources/probe-claims.txt" && bad "Resources/probe-claims.txt: a line that is not a claim id"
  fi
  for f in $NVGB_FACADE; do [ -f "$M/$f" ] || bad "no Contents/MacOS/$f"; done
  local closure drv
  closure=$(ls "$M"/nvg-closure-*.manifest 2>/dev/null | head -1)
  if [ -z "$closure" ]; then bad "no Contents/MacOS/nvg-closure-*.manifest"; drv=
  else
    drv=$(nvgb_driver "$closure")
    [ -n "$drv" ] || bad "$(basename "$closure"): no NVGM line"
    [ "$(basename "$closure")" = "nvg-closure-$drv.manifest" ] || bad "$(basename "$closure") names driver $drv"
  fi
  # 4. every manifest: its digest, and each module it names present in the closure with that SHA-256
  local V=$B/Contents/vendor-local/$drv m line name sha
  [ -n "$drv" ] && { [ -d "$V" ] || bad "no Contents/vendor-local/$drv"; }
  for m in "$M"/nvg-closure-*.manifest "$M"/nvg-optional-*.manifest; do
    [ -f "$m" ] || continue
    nvgb_manifest_ok "$m" || bad "$(basename "$m"): digest (END line) does not match its lines"
    while read -r name sha; do
      if [ ! -f "$V/$name" ]; then bad "$(basename "$m"): module $name missing from vendor-local/$drv"
      elif [ "$(nvgb_sha "$V/$name")" != "$sha" ]; then bad "$(basename "$m"): $name SHA-256 differs from the manifest"; fi
    done < <(awk '$1 == "M" { print $3, $5 }' "$m")
  done
  # 5. what the Mach-O files load: only the system, or a sibling by @loader_path
  # otool comes with the Command Line Tools, which a user's Mac lacks (the build checked this bundle with them)
  for f in "$M"/*; do
    [ -f "$f" ] && nvgb_devtools || continue
    case $(basename "$f") in *.manifest) continue ;; esac
    while read -r dep; do
      case $dep in
      /usr/lib/*|/System/*) ;;
      @loader_path/*) [ -f "$M/${dep#@loader_path/}" ] || bad "$(basename "$f") loads $dep, not in Contents/MacOS" ;;
      *) bad "$(basename "$f") loads $dep (only /usr/lib, /System or @loader_path siblings)" ;;
      esac
    done < <(otool -L "$f" | tail -n +2 | awk '{print $1}' | grep -v "^$(basename "$f")\$" | grep -v ':$')
  done
  # 6. the signature seals everything (ad-hoc is enough for a bundle Metal loads on this system; codesign says)
  codesign --verify --strict "$B" > /dev/null 2>&1 || bad "codesign --verify --strict fails: $(codesign --verify --strict "$B" 2>&1 | head -1)"
  return $n
}
