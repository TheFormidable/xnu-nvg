#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# NVGMetal package 8: turn the bundle build_macos.sh made into a self-contained one, ready for /Library/GPUBundles.
#   metal/install/make_bundle.sh [--validation] BUILD_OUT [RUNTIME_DIR]
# BUILD_OUT: the folder build_macos.sh wrote (BUILD_OUT/NVGMetal.bundle). RUNTIME_DIR: the runtime's build folder (the
# facade, its bridge runtimes and its manifests); by default the real folder of the bundle's libnvg_vulkan.dylib link.
# The vendor closure is RUNTIME_DIR/../vendor-local/<driver>, the place the facade itself looks (nvg_loader.c locate).
# Writes BUILD_OUT/install/NVGMetal.bundle: everything copied (no link), checked (nvgmetal_bundle.sh nvgb_verify) and
# ad-hoc signed. Needs no root and changes nothing outside BUILD_OUT. Install it with nvgmetal_install.sh.
# --validation (D7, K1 validation boots only): writes BUILD_OUT/install-validation/NVGMetal.bundle instead, the same
# bundle plus Contents/Resources/probe-claims.txt with the ids of metal/install/probe-claims-validation.txt, so that
# every process (WindowServer too) answers those pending claims YES, logged "NOT validated" (NVGMTLCaps.m).
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
VALID=0
[ "${1:-}" = --validation ] && { VALID=1; shift; }
[ $# -ge 1 ] && [ $# -le 2 ] || { echo "usage: $0 [--validation] BUILD_OUT [RUNTIME_DIR]" >&2; exit 2; }
. "$here/nvgmetal_bundle.sh"
OUT=$(cd "$1" && pwd)
SRC=$OUT/NVGMetal.bundle
[ -f "$SRC/Contents/MacOS/NVGMetal" ] || { echo "NVGMETAL_PACK NO_BUNDLE: $SRC (run metal/frontal/build_macos.sh $OUT first)"; exit 2; }
if [ $# -eq 2 ]; then RT=$(cd "$2" && pwd -P)
else
  link=$SRC/Contents/MacOS/libnvg_vulkan.dylib
  [ -e "$link" ] || { echo "NVGMETAL_PACK NO_RUNTIME: $link does not lead to a file (build the runtime, or pass RUNTIME_DIR)"; exit 2; }
  RT=$(dirname "$(realpath "$link")")   # through every link: the facade's own folder
fi
# the closure of the release being built (NVG_DRIVER_VERSION): build/ may still hold another release's manifest
closure=
[ -n "${NVG_DRIVER_VERSION:-}" ] && [ -f "$RT/nvg-closure-$NVG_DRIVER_VERSION.manifest" ] && closure=$RT/nvg-closure-$NVG_DRIVER_VERSION.manifest
[ -n "$closure" ] || closure=$(ls "$RT"/nvg-closure-*.manifest 2>/dev/null | head -1)
[ -n "$closure" ] || { echo "NVGMETAL_PACK NO_MANIFEST: no nvg-closure-*.manifest in $RT"; exit 2; }
drv=$(nvgb_driver "$closure")
VENDOR_ROOT=$(printenv NVG_VENDOR_ROOT || true)
[ -n "$VENDOR_ROOT" ] || VENDOR_ROOT="$(cd "$RT/../vendor-local" && pwd -P)"
VEND=$(cd "$VENDOR_ROOT/$drv" 2>/dev/null && pwd -P) || { echo "NVGMETAL_PACK NO_VENDOR: $VENDOR_ROOT/$drv"; exit 2; }
for f in $NVGB_FACADE; do [ -f "$RT/$f" ] || { echo "NVGMETAL_PACK NO_FACADE: $RT/$f"; exit 2; }; done
for f in $NVGB_LAYOUTS; do
  [ -s "$SRC/Contents/Resources/$f" ] || { echo "NVGMETAL_PACK NO_LAYOUT: $SRC/Contents/Resources/$f (metal/frontal/${f%%/*})"; exit 2; }
done
CLAIMS=
if [ $VALID = 1 ]; then
  # the ids of the claim table (metal/core/nvg_caps_claims.h, generated from metal/caps/nvgmetal-caps.json) that a
  # probe can turn on: a typo or an off claim would only show as "refused" in the device's log, so refuse it here
  table=$here/../core/nvg_caps_claims.h
  CLAIMS=$(grep -vE '^[[:space:]]*(#|$)' "$here/probe-claims-validation.txt" | tr -d ' \t')
  [ -n "$CLAIMS" ] || { echo "NVGMETAL_PACK NO_CLAIMS: metal/install/probe-claims-validation.txt is empty"; exit 2; }
  for c in $CLAIMS; do
    row=$(grep -E "^[[:space:]]*\{ \"$c\"," "$table" || true)
    [ -n "$row" ] || { echo "NVGMETAL_PACK BAD_CLAIM: $c is not in the claim table ($table)"; exit 2; }
    [[ $row == *NVG_CLAIM_OFF* ]] && { echo "NVGMETAL_PACK BAD_CLAIM: $c is off (a probe never answers it)"; exit 2; }
  done
fi

INST=$OUT/install; [ $VALID = 1 ] && INST=$OUT/install-validation
DST=$INST/NVGMetal.bundle
rm -rf "$INST"; mkdir -p "$INST"
# the build's bundle, without its link to the runtime; then the runtime and the closure as plain files (-L: a link in
# the source becomes the file it names)
cp -R "$SRC" "$DST"
rm -f "$DST/Contents/MacOS/libnvg_vulkan.dylib"
rm -rf "$DST/Contents/_CodeSignature" "$DST/Contents/Resources/probe-claims.txt"
[ $VALID = 1 ] && printf '%s\n' $CLAIMS > "$DST/Contents/Resources/probe-claims.txt"
for f in $NVGB_FACADE $NVGB_FACADE_OPTIONAL; do
  if [ -f "$RT/$f" ]; then cp -L "$RT/$f" "$DST/Contents/MacOS/$f"; fi
done
cp -L "$closure" "$DST/Contents/MacOS/"
for m in "$RT"/nvg-optional-*.manifest; do
  if [ -f "$m" ]; then cp -L "$m" "$DST/Contents/MacOS/"; fi
done
mkdir -p "$DST/Contents/vendor-local"
# on the Mac an APFS clone: the same files as vendor-local, no extra disk (copy-on-write); 4.6 GB per build otherwise
if [ "$(uname -s)" = Darwin ]; then cp -cRL "$VEND" "$DST/Contents/vendor-local/$drv"
else cp -RL "$VEND" "$DST/Contents/vendor-local/$drv"; fi
# NVG_VENDOR_LIKE=DIR: pack only the vendor files DIR also has (another package's copy), leaving out whatever else
# was put into vendor-local, e.g. CUDA toolkit libraries of another job (23-dic: 5 GB of them got into a bundle).
# native/build_inproc.sh honors it too and writes no optional manifest for them.
if [ -n "${NVG_VENDOR_LIKE:-}" ]; then
  [ -d "$NVG_VENDOR_LIKE" ] || { echo "NVGMETAL_PACK NO_VENDOR_LIKE: $NVG_VENDOR_LIKE"; exit 2; }
  (cd "$DST/Contents/vendor-local/$drv" && find . -type f | while IFS= read -r f; do
    [ -f "$NVG_VENDOR_LIKE/$f" ] || { rm -f "$f"; echo "NVGMETAL_PACK LEFT_OUT ${f#./}"; }
  done)
fi
# never used on macOS: NVIDIA's 32-bit libraries (nothing 32-bit runs) and a second copy of the GSP firmware (the RM
# loads the one the installer puts in /Library/Application Support/xnu-nvg/firmware, from the package's firmware/)
rm -rf "$DST/Contents/vendor-local/$drv/32" "$DST/Contents/vendor-local/$drv/firmware"
# what was packed, for whoever reads an installed bundle later
{
  echo "NVGMetal.bundle packed $(date -u +%Y-%m-%dT%H:%M:%SZ)"
  echo "frontal $SRC"
  echo "runtime $RT"
  echo "vendor $VEND"
  echo "driver $drv"
  echo "variant $(nvgb_variant "$DST")"
  echo "compute_layout_sha256 $(cat "$DST/Contents/Resources/compute-layout/rules.txt" "$DST/Contents/Resources/compute-layout/layout.txt" | nvgb_sha /dev/stdin | cut -c1-16)"
  echo "graphics_layout_sha256 $(cat "$DST"/Contents/Resources/graphics-layout/{rules,vertex,fragment}.txt | nvgb_sha /dev/stdin | cut -c1-16)"
  echo "frontal_sha256 $(nvgb_sha "$DST/Contents/MacOS/NVGMetal")"
  echo "facade_sha256 $(nvgb_sha "$DST/Contents/MacOS/libnvg_vulkan.dylib")"
  echo "closure_manifest_sha256 $(awk '$1 == "END" { print $2; exit }' "$DST/Contents/MacOS/nvg-closure-$drv.manifest")"
} > "$DST/Contents/Resources/nvgmetal-install.txt"
# every process that asks Metal for the device reads it (WindowServer as _windowserver, apps as their user): readable
# by all, writable by none but the owner (the closure's own folder may be private, as it is on the Mac)
chmod -R u+rwX,go+rX,go-w "$DST"
# ad-hoc signature: every file next to the frontal first (the dylibs, and the manifests the loader reads from there:
# codesign takes a file in Contents/MacOS for nested code), then the bundle, which seals them and every other file
for f in "$DST"/Contents/MacOS/*; do
  if [ "$(basename "$f")" != NVGMetal ]; then codesign -s - --force "$f" > /dev/null; fi
done
codesign -s - --force "$DST" > /dev/null
if probs=$(nvgb_verify "$DST"); then
  size=$(du -sk "$DST" | awk '{print $1}')
  echo "NVGMETAL_PACK PASS $DST $(nvgb_variant "$DST") driver $drv frontal $(nvgb_sha "$DST/Contents/MacOS/NVGMetal" | cut -c1-16) $((size / 1024)) MiB"
else
  echo "$probs"; echo "NVGMETAL_PACK FAIL $DST"; exit 1
fi
