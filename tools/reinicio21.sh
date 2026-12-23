#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# tools/reinicio21.sh: on the Mac that has reinicio20 installed, build what reinicio21 changes and leave it in
# build/reinicio21-usb for tools/reinicio21_instalar.sh. No sudo, no GPU, nothing is installed.
#   new: the four kexts (XnuNvgRM with xnvg-sysmem), NVGMetal (runtime included; NVG_PASS_DUMP with binds), NVGGL
#   reused from build/reinicio20-usb (sources unchanged): NMHDA
#   left as installed: NVGVideo
set -euo pipefail
X=$(cd "$(dirname "$0")/.." && pwd -P); cd "$X"
BASE=$X/build/reinicio20-usb; S=$X/build/tanda-reinicio21; T=$X/build/reinicio21-usb
A=$BASE/nmhda
INSTALLED=74b6c057   # the commit reinicio20 was built from
die() { echo "REINICIO21 FAIL: $*"; exit 1; }
[ -d "$BASE/nvgrm" ] && [ -d "$BASE/nvgdisplay" ] && [ -d "$BASE/nvga" ] && [ -d "$BASE/nvgfb" ] || die "falta $BASE (nvgrm, nvgdisplay, nvga, nvgfb, nmhda)"
[ -d "$A/NMHDA.kext" ] || die "falta $A/NMHDA.kext"
git cat-file -e "$INSTALLED^{commit}" 2>/dev/null || die "falta el commit $INSTALLED (git fetch)"
for c in 3f863f5e dfbbfe14 3e9b09f3; do
  git merge-base --is-ancestor "$c" HEAD 2>/dev/null || die "el checkout no lleva $c (git pull)"
done
ch=$(git diff --name-only "$INSTALLED" -- metal/video ':!*.md')
[ -z "$ch" ] || die "cambió NVGVideo, que este guion no instala: $ch"
git diff --quiet 9e93846f -- kernel/audio/nmhda ':!*.md' || die "NMHDA cambió desde que se compiló $A; recompilar (kernel/audio/nmhda/build.sh)"
rm -rf "$S"
export NVG_VENDOR_LIKE="$BASE/nvgmetal/NVGMetal.bundle/Contents/vendor-local/$(cat "$BASE/DRIVER")"   # make_bundle.sh
XNVG_SIN_PAQUETE=1 bash tools/compilar.sh reinicio21
[ "$(cat "$S/FIRMA")" = b2 ] || die "sin firma B2 (~/xnu-nvg-signing); el equipo arranca con AMFI encendido"
# make_bundle.sh copies all of vendor-local: the bundle must carry the same vendor files as reinicio20's (same driver),
# or something stray (CUDA libraries of another job) got in
vl() { (cd "$1/nvgmetal/NVGMetal.bundle/Contents/vendor-local" && find . -type f | LC_ALL=C sort); }
diff <(vl "$BASE") <(vl "$S") || die "NVGMetal.bundle no lleva los mismos ficheros de NVIDIA que reinicio20 (arriba)"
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
echo "REINICIO21 PASS $T ($(git rev-parse --short HEAD))"
echo "Sondas sin instalar (con el cerrojo de GPU): tools/tanda_final.sh sondas build/reinicio21-usb build/independent/metal"
