#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# tools/reinicio22.sh: on the Mac that has reinicio21 installed, build what reinicio22 changes and leave it in
# build/reinicio22-usb for tools/reinicio22_instalar.sh. No sudo, no GPU, nothing is installed.
#   new: the four kexts (XnuNvgRM frees the channel group on GSP when its memory reservation fails; NVGFramebuffer
#        with 512 timings and HiDPI modes visible; NVGA tile page-off diag), NVGMetal (stand-ins reused across command
#        buffers, soft VRAM gate on, a layout transition is not a GPU write), NVGGL
#   reused from build/reinicio21-usb (sources unchanged): NMHDA
#   left as installed: NVGVideo
set -euo pipefail
X=$(cd "$(dirname "$0")/.." && pwd -P); cd "$X"
BASE=$X/build/reinicio21-usb; S=$X/build/tanda-reinicio22; T=$X/build/reinicio22-usb
A=$BASE/nmhda
INSTALLED=acdb705f   # the commit reinicio21 was built from
die() { echo "REINICIO22 FAIL: $*"; exit 1; }
[ -d "$BASE/nvgrm" ] && [ -d "$BASE/nvgdisplay" ] && [ -d "$BASE/nvga" ] && [ -d "$BASE/nvgfb" ] || die "falta $BASE (nvgrm, nvgdisplay, nvga, nvgfb, nmhda)"
[ -d "$A/NMHDA.kext" ] || die "falta $A/NMHDA.kext"
git cat-file -e "$INSTALLED^{commit}" 2>/dev/null || die "falta el commit $INSTALLED (git fetch)"
for c in ba4e2cc5 fe92165f 1b7853b5 6bc1ba70 588ad0e3 66a6e2bd; do
  git merge-base --is-ancestor "$c" HEAD 2>/dev/null || die "el checkout no lleva $c (git pull)"
done
ch=$(git diff --name-only "$INSTALLED" -- metal/video ':!*.md')
[ -z "$ch" ] || die "cambió NVGVideo, que este guion no instala: $ch"
git diff --quiet 9e93846f -- kernel/audio/nmhda ':!*.md' || die "NMHDA cambió desde que se compiló $A; recompilar (kernel/audio/nmhda/build.sh)"
rm -rf "$S"
export NVG_VENDOR_LIKE="$BASE/nvgmetal/NVGMetal.bundle/Contents/vendor-local/$(cat "$BASE/DRIVER")"   # make_bundle.sh
XNVG_SIN_PAQUETE=1 bash tools/compilar.sh reinicio22
[ "$(cat "$S/FIRMA")" = b2 ] || die "sin firma B2 (~/xnu-nvg-signing); el equipo arranca con AMFI encendido"
# make_bundle.sh copies all of vendor-local: the bundle must carry the same vendor files as reinicio21's (same driver),
# or something stray (CUDA libraries of another job) got in
vl() { (cd "$1/nvgmetal/NVGMetal.bundle/Contents/vendor-local" && find . -type f | LC_ALL=C sort); }
diff <(vl "$BASE") <(vl "$S") || die "NVGMetal.bundle no lleva los mismos ficheros de NVIDIA que reinicio21 (arriba)"
rm -rf "$T"; mkdir -p "$T/nmhda"
cp -Rp "$S/nvgrm" "$S/nvgdisplay" "$S/nvga" "$S/nvgfb" "$S/nvgmetal" "$S/nvggl" "$T/"
cp -Rp "$A/NMHDA.kext" "$T/nmhda/"
(cd "$T/nmhda" && find NMHDA.kext -type f | LC_ALL=C sort | while read -r f; do shasum -a 256 "$f"; done) > "$T/nmhda/SHA256SUMS"   # k1_usb.sh checks it
cp "$S/DRIVER" "$S/FIRMA" "$T/"
# NMHDA is a Lilu plugin: check it against the OpenCore that will load it
D=$(diskutil list external physical | awk '/EFI|NO NAME/{print $NF; exit}'); [ -n "$D" ] || die "no veo la USB de OpenCore"
diskutil mount "$D" >/dev/null || die "no monta la USB"
V=$(diskutil info "$D" | sed -n 's/^ *Mount Point: *//p'); [ -d "$V/EFI/OC/Kexts" ] || die "en '$V' no está OpenCore"
NVG_EXTRA_KEXTS="$V/EFI/OC/Kexts" bash tools/check_paquete.sh "$T" || die "el paquete no pasa check_paquete"
(cd "$T" && find . -type f -path '*Contents/MacOS/*' | sort | while read -r f; do shasum -a 256 "$f"; done) > "$T/SHA256SUMS"
echo "REINICIO22 PASS $T ($(git rev-parse --short HEAD))"
echo "Sondas sin instalar (con el cerrojo de GPU): tools/tanda_final.sh sondas build/reinicio22-usb build/independent/metal"
