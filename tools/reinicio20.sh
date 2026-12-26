#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# tools/reinicio20.sh: on the Mac that has reinicio19 installed, build what reinicio20 changes and leave it in
# build/reinicio20-usb for tools/reinicio20_instalar.sh. No sudo, no GPU, nothing is installed.
#   new: NVGAccelerator and NVGFramebuffer (HDMI deadlock), NVGMetal (runtime included), NVGGL
#   reused from build/reinicio19-usb (sources unchanged): XnuNvgRM, NVGDisplay and NMHDA
#   left as installed: NVGVideo
set -euo pipefail
X=$(cd "$(dirname "$0")/.." && pwd -P); cd "$X"
BASE=$X/build/reinicio19-usb; S=$X/build/tanda-reinicio20; T=$X/build/reinicio20-usb
A=$BASE/nmhda
INSTALLED=f28bbf2f   # the commit reinicio19 was built from
die() { echo "REINICIO20 FAIL: $*"; exit 1; }
[ -d "$BASE/nvgrm" ] && [ -d "$BASE/nvgdisplay" ] || die "falta $BASE (nvgrm, nvgdisplay, nmhda)"
[ -d "$A/NMHDA.kext" ] || die "falta $A/NMHDA.kext"
git cat-file -e "$INSTALLED^{commit}" 2>/dev/null || die "falta el commit $INSTALLED (git fetch)"
for c in 58996c94 2cf30943 99f9ce4f 6d7982d5; do
  git merge-base --is-ancestor "$c" HEAD 2>/dev/null || die "el checkout no lleva $c (git pull)"
done
ch=$(git diff --name-only "$INSTALLED" -- kernel metal/video ':!kernel/nvgfb' ':!kernel/accel' ':!kernel/audio' ':!*/host/*' ':!*.md')
[ -z "$ch" ] || die "cambiaron piezas que este guion reutiliza o no toca: $ch"
git diff --quiet 9e93846f -- kernel/audio/nmhda ':!*.md' || die "NMHDA cambió desde que se compiló $A; recompilar (kernel/audio/nmhda/build.sh)"
rm -rf "$S"
XNVG_SIN_PAQUETE=1 bash tools/compilar.sh reinicio20
[ "$(cat "$S/FIRMA")" = b2 ] || die "sin firma B2 (~/xnu-nvg-signing); el equipo arranca con AMFI encendido"
rm -rf "$T"; mkdir -p "$T/nmhda"
cp -Rp "$S/nvga" "$S/nvgmetal" "$S/nvggl" "$S/nvgfb" "$T/"
cp -Rp "$BASE/nvgrm" "$BASE/nvgdisplay" "$T/"
cp -Rp "$A/NMHDA.kext" "$T/nmhda/"
(cd "$T/nmhda" && find NMHDA.kext -type f | LC_ALL=C sort | while read -r f; do shasum -a 256 "$f"; done) > "$T/nmhda/SHA256SUMS"   # k1_usb.sh checks it
cp "$S/DRIVER" "$S/FIRMA" "$T/"
# NMHDA is a Lilu plugin: check it against the OpenCore that will load it
D=$(diskutil list external physical | awk '/EFI|NO NAME/{print $NF; exit}'); [ -n "$D" ] || die "no veo la USB de OpenCore"
diskutil mount "$D" >/dev/null || die "no monta la USB"
V=$(diskutil info "$D" | sed -n 's/^ *Mount Point: *//p'); [ -d "$V/EFI/OC/Kexts" ] || die "en '$V' no está OpenCore"
NVG_EXTRA_KEXTS="$V/EFI/OC/Kexts" bash tools/check_paquete.sh "$T" || die "el paquete no pasa check_paquete"
(cd "$T" && find . -type f -path '*Contents/MacOS/*' | sort | while read -r f; do shasum -a 256 "$f"; done) > "$T/SHA256SUMS"
echo "REINICIO20 PASS $T ($(git rev-parse --short HEAD))"
echo "Sondas sin instalar (con el cerrojo de GPU): tools/tanda_final.sh sondas build/reinicio20-usb build/independent/metal"
