#!/bin/bash
# b2_sign_extra.sh DIR IDENTITY KEYCHAIN: sign with the B2 identity (docs/B2-AMFI.md) every Mach-O of a tanda DIR that
# loads in a process with AMFI on, besides NVGMetal.bundle (nvgmetal_elfsign.sh does that one):
#   DIR/nvggl/NVGGL.bundle, libnvggl_nv.dylib, nvggl_publish, libnvg_vulkan.dylib, and NVGGL.loader (a standalone copy of
#   the bundle's executable for nvggl_install.sh's loader path, signed on its own so it is valid outside the bundle);
#   DIR/vtplugin/NVGVideoDecoder.bundle.
# Entitlements and flags (hardened runtime) that a file has now are kept. Then codesign --verify --strict and the chain.
set -u
[ $# -eq 3 ] || { echo "usage: $0 DIR IDENTITY KEYCHAIN" >&2; exit 2; }
D=$1; ID=$2; KC=$3
die() { echo "B2_SIGN FAIL $*"; exit 1; }
[ -f "$(dirname "$KC")/keychain.pass" ] && security unlock-keychain -p "$(cat "$(dirname "$KC")/keychain.pass")" "$KC"
KC_ABS=$(cd "$(dirname "$KC")" && pwd)/$(basename "$KC")
kc_orig=(); while IFS= read -r l; do l=${l#"${l%%[![:space:]]*}"}; l=${l#\"}; l=${l%\"}; [ -n "$l" ] && kc_orig+=("$l"); done \
  < <(security list-keychains -d user)
case " ${kc_orig[*]-} " in *" $KC_ABS "*) ;; *) security list-keychains -d user -s ${kc_orig[@]+"${kc_orig[@]}"} "$KC_ABS"; kc_restore=1;; esac
trap '[ -n "${kc_restore:-}" ] && security list-keychains -d user -s ${kc_orig[@]+"${kc_orig[@]}"}' EXIT
sign() {  # sign PATH [IDENTIFIER]
  local p=$1 meta=() idf=()
  codesign -d "$p" >/dev/null 2>&1 && meta=(--preserve-metadata=entitlements,flags)
  [ -n "${2:-}" ] && idf=(-i "$2")
  local try; for try in 1 2; do  # once a signing ran with the keychain not yet visible: retry once
    codesign -s "$ID" --force --timestamp=none --keychain "$KC" ${meta[@]+"${meta[@]}"} ${idf[@]+"${idf[@]}"} "$p" 2>&1 | grep -v 'replacing existing signature'
    codesign -dvv "$p" 2>&1 | grep -q '^Authority=.*Root' && break; sleep 2
  done
  codesign --verify --strict "$p" || die "$p: verify"
  codesign -dvv "$p" 2>&1 | grep -q '^Authority=.*Root' || die "$p: chain does not reach the CA"
  echo "signed $p $(codesign -dvv "$p" 2>&1 | sed -n 's/^Authority=//p' | paste -sd'>' -)"
}
G=$D/nvggl
if [ -d "$G/NVGGL.bundle" ]; then
  bid=$(/usr/libexec/PlistBuddy -c 'Print CFBundleIdentifier' "$G/NVGGL.bundle/Contents/Info.plist")
  sign "$G/NVGGL.bundle"
  cp "$G/NVGGL.bundle/Contents/MacOS/NVGGL" "$G/NVGGL.loader" && sign "$G/NVGGL.loader" "$bid"
  for f in libnvggl_nv.dylib nvggl_publish libnvg_vulkan.dylib; do [ -f "$G/$f" ] && sign "$G/$f"; done
fi
[ -d "$D/vtplugin/NVGVideoDecoder.bundle" ] && sign "$D/vtplugin/NVGVideoDecoder.bundle"
codesign --verify --deep --strict "$G/NVGGL.bundle" 2>/dev/null || [ ! -d "$G/NVGGL.bundle" ] || die "NVGGL.bundle deep verify"
[ -d "$D/vtplugin/NVGVideoDecoder.bundle" ] && { codesign --verify --deep --strict "$D/vtplugin/NVGVideoDecoder.bundle" || die "VT deep verify"; }
echo "B2_SIGN PASS $D"
