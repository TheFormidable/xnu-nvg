#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# tools/reinicio23.sh: on the Mac that has reinicio22 installed, build what reinicio23 changes and leave it in
# build/reinicio23-usb for tools/reinicio23_instalar.sh. No sudo, no GPU, nothing is installed.
#   new: the four kexts (NVGA re-uploads a CPU write after a DIRTY; NVGFramebuffer turns HiDPI on by itself only on
#        dense panels), NVGMetal (the VRAM gate measures against the RM), NVGGL
#   reused from build/reinicio22-usb (sources unchanged): NMHDA
#   left as installed: NVGVideo
set -euo pipefail
X=$(cd "$(dirname "$0")/.." && pwd -P); cd "$X"
BASE=$X/build/reinicio22-usb; S=$X/build/tanda-reinicio23; T=$X/build/reinicio23-usb
A=$BASE/nmhda
INSTALLED=9714abd3   # the commit reinicio22 was built from
die() { echo "REINICIO23 FAIL: $*"; exit 1; }
[ -d "$BASE/nvgrm" ] && [ -d "$BASE/nvgdisplay" ] && [ -d "$BASE/nvga" ] && [ -d "$BASE/nvgfb" ] || die "falta $BASE (nvgrm, nvgdisplay, nvga, nvgfb, nmhda)"
[ -d "$A/NMHDA.kext" ] || die "falta $A/NMHDA.kext"
git cat-file -e "$INSTALLED^{commit}" 2>/dev/null || die "falta el commit $INSTALLED (git fetch)"
for c in 588ad0e3 66a6e2bd 900448ba 7e77adf4 f67edb8e; do
  git merge-base --is-ancestor "$c" HEAD 2>/dev/null || die "el checkout no lleva $c (git pull)"
done
ch=$(git diff --name-only "$INSTALLED" -- metal/video ':!*.md')
[ -z "$ch" ] || die "cambió NVGVideo, que este guion no instala: $ch"
git diff --quiet 9e93846f -- kernel/audio/nmhda ':!*.md' || die "NMHDA cambió desde que se compiló $A; recompilar (kernel/audio/nmhda/build.sh)"
rm -rf "$S"
export NVG_VENDOR_LIKE="$BASE/nvgmetal/NVGMetal.bundle/Contents/vendor-local/$(cat "$BASE/DRIVER")"   # make_bundle.sh
XNVG_SIN_PAQUETE=1 bash tools/compilar.sh reinicio23
[ "$(cat "$S/FIRMA")" = b2 ] || die "sin firma B2 (~/xnu-nvg-signing); el equipo arranca con AMFI encendido"
# make_bundle.sh copies all of vendor-local: the bundle must carry the same vendor files as reinicio22's (same driver),
# or something stray (CUDA libraries of another job) got in
vl() { (cd "$1/nvgmetal/NVGMetal.bundle/Contents/vendor-local" && find . -type f | LC_ALL=C sort); }
diff <(vl "$BASE") <(vl "$S") || die "NVGMetal.bundle no lleva los mismos ficheros de NVIDIA que reinicio22 (arriba)"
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
echo "REINICIO23 PASS $T ($(git rev-parse --short HEAD))"
echo "Sondas sin instalar (con el cerrojo de GPU): tools/tanda_final.sh sondas build/reinicio23-usb build/independent/metal"
