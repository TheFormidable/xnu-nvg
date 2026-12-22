#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# tools/reinicio18.sh: on the Mac that has reinicio17 installed, build what reinicio18 changes and leave it in
# build/reinicio18-usb for `tools/tanda_final.sh instalar`. No sudo, no GPU, nothing is installed.
#   new: NVGAccelerator, NVGMetal (runtime included) and NVGGL (its present log, PC3), B2 signed
#   reused from build/reinicio17-usb (sources unchanged): XnuNvgRM and NVGDisplay for the stick
#   left as installed: NVGFramebuffer, NVGVideo. NMHDA is not carried (it hung the Mac when engaged), so the
#   stick goes back to SimpleHDA.
set -euo pipefail
X=$(cd "$(dirname "$0")/.." && pwd -P); cd "$X"
BASE=$X/build/reinicio17-usb; S=$X/build/tanda-reinicio18; T=$X/build/reinicio18-usb
INSTALLED=b54c34d7   # the commit reinicio17 was built from
MINIMUM=96381ab1     # reinicio18 needs at least this one (the retry without optimization really does it)
die() { echo "REINICIO18 FAIL: $*"; exit 1; }
[ -d "$BASE/nvgrm" ] && [ -d "$BASE/nvgdisplay" ] || die "falta $BASE (nvgrm y nvgdisplay)"
git cat-file -e "$INSTALLED^{commit}" 2>/dev/null || die "falta el commit $INSTALLED (git fetch)"
git merge-base --is-ancestor "$MINIMUM" HEAD 2>/dev/null || die "el checkout es anterior a $MINIMUM (git pull)"
# the two build scripts left out only gained an optional ccache (af8a1a4f): the binaries they make do not change
ch=$(git diff --name-only "$INSTALLED" -- kernel metal/video ':!kernel/accel' ':!kernel/audio' ':!*/host/*' ':!*.md' \
  ':!kernel/k0c/build_rm_macho.sh' ':!kernel/uvm/ukc/build_uvm_ukc.sh')
[ -z "$ch" ] || die "cambiaron piezas que este guion reutiliza o no toca: $ch"
rm -rf "$S"
XNVG_SIN_PAQUETE=1 bash tools/compilar.sh reinicio18
[ "$(cat "$S/FIRMA")" = b2 ] || die "sin firma B2 (~/xnu-nvg-signing); el equipo arranca con AMFI encendido"
rm -rf "$T"; mkdir -p "$T"
cp -Rp "$S/nvga" "$S/nvgmetal" "$S/nvggl" "$T/"
cp -Rp "$BASE/nvgrm" "$BASE/nvgdisplay" "$T/"
cp "$S/DRIVER" "$S/FIRMA" "$T/"
bash tools/check_paquete.sh "$T" || die "el paquete no pasa check_paquete"
(cd "$T" && find . -type f -path '*Contents/MacOS/*' | sort | while read -r f; do shasum -a 256 "$f"; done) > "$T/SHA256SUMS"
echo "REINICIO18 PASS $T ($(git rev-parse --short HEAD))"
echo "Sondas sin instalar (con el cerrojo de GPU): tools/tanda_final.sh sondas build/reinicio18-usb build/independent/metal"
