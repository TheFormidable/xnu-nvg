#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# tools/reinicio.sh: the one script for a reboot's tanda (replaces the per-reboot reinicioN*.sh). N is a name such as
# reinicio24; the packages live in build/N-usb.
#   tools/reinicio.sh compilar N BASE COMMIT   on the Mac that has BASE installed (built from COMMIT): build what N
#        changes into build/N-usb. No sudo, no GPU, nothing is installed. NMHDA is BASE's unless its sources changed.
#        If NVGVideo changed, its VideoToolbox plug-in goes in too, and BASE keeps the installed one for "vuelta".
#   tools/reinicio.sh instalar N VUELTA [safari] [hidpi] [hdr] [recuperar] [vuelta]   what Isaac runs (no sudo in front):
#        installs N with HiDPI and HDR10 off ("hidpi", "hdr" force them on) and restarts only after Enter; "vuelta" puts VUELTA back.
#        Works from a boot of the internal disk with the OpenCore stick plugged in.
set -u
[ "$(id -u)" != 0 ] || { echo "sin sudo delante: el guion lo pide"; exit 2; }
X=$(cd "$(dirname "$0")/.." && pwd -P); cd "$X" || exit 2
uso() { sed -n '3,10p' "$0" | sed 's/^# \{0,1\}//'; exit 2; }
die() { echo; echo "FALLÓ: $*. NO se reinicia. Pega las últimas líneas."; exit 1; }
compilar() {
  set -euo pipefail
  N=${1:?N}; BN=${2:?BASE}; INSTALLED=${3:?COMMIT}
  BASE=$X/build/$BN-usb; S=$X/build/tanda-$N; T=$X/build/$N-usb; A=$BASE/nmhda
[ -d "$BASE/nvgrm" ] && [ -d "$BASE/nvgdisplay" ] && [ -d "$BASE/nvga" ] && [ -d "$BASE/nvgfb" ] || die "falta $BASE (nvgrm, nvgdisplay, nvga, nvgfb, nmhda)"
[ -d "$A/NMHDA.kext" ] || die "falta $A/NMHDA.kext"
git cat-file -e "$INSTALLED^{commit}" 2>/dev/null || die "falta el commit $INSTALLED (git fetch)"
git merge-base --is-ancestor "$INSTALLED" HEAD 2>/dev/null || die "el checkout no lleva $INSTALLED (git pull)"
ch=$(git diff --name-only "$INSTALLED" -- metal/video ':!*.md')
VT=; P=/Library/Video/Plug-Ins/NVGVideoDecoder.bundle   # the decoder is also inside NVGMetal.bundle
if [ -n "$ch" ] && [ -d "$P" ]; then
  VT=1; [ -d "$BASE/vtplugin" ] || { mkdir -p "$BASE/vtplugin" && cp -Rp "$P" "$BASE/vtplugin/" || die "no pude guardar $P en $BASE"; }
fi
# NMHDA: BASE's while its sources are those it was built from; if they changed, the one compilar.sh builds below (in $S)
# NVG_NMHDA_BASE=1 keeps BASE's anyway (sources differ only in comments): nothing is downloaded or rebuilt
NUEVA_A=; git diff --quiet "$INSTALLED" -- kernel/audio/nmhda ':!*.md' || NUEVA_A=1
if [ "${NVG_NMHDA_BASE:-0}" = 1 ]; then NUEVA_A=; export XNVG_SIN_NMHDA=1; fi
rm -rf "$S"
DRV=$(cat "$BASE/DRIVER")
# the vendor files BASE carries plus the ones Frame Generation and Smooth Motion add (make_bundle.sh only asks
# whether each name exists here, so empty files are enough)
ADD="libnvidia-ngx-dlssg.so.310.9.16 libnvidia-present.so.$DRV"
L=$(mktemp -d)
(cd "$BASE/nvgmetal/NVGMetal.bundle/Contents/vendor-local/$DRV" && find . -type f) | while IFS= read -r f; do mkdir -p "$L/$(dirname "$f")"; : > "$L/$f"; done
for f in $ADD; do : > "$L/$f"; done
export NVG_VENDOR_LIKE="$L"
XNVG_SIN_PAQUETE=1 bash tools/compilar.sh $N
[ "$(cat "$S/FIRMA")" = b2 ] || die "sin firma B2 (~/xnu-nvg-signing); el equipo arranca con AMFI encendido"
# make_bundle.sh copies all of vendor-local: the bundle must carry the same vendor files as $BN's (same driver),
# or something stray (CUDA libraries of another job) got in
vl() { (cd "$1/nvgmetal/NVGMetal.bundle/Contents/vendor-local" && find . -type f | LC_ALL=C sort); }
diff <({ vl "$BASE"; for f in $ADD; do printf './%s/%s\n./%s/%s.nvgx\n' "$DRV" "$f" "$DRV" "$f"; done; } | LC_ALL=C sort -u) <(vl "$S") || die "NVGMetal.bundle no lleva los mismos ficheros de NVIDIA que $BN (arriba)"
rm -rf "$T"; mkdir -p "$T/nmhda"
cp -Rp "$S/nvgrm" "$S/nvgdisplay" "$S/nvga" "$S/nvgfb" "$S/nvgmetal" "$S/nvggl" "$T/"
[ -z "$NUEVA_A" ] || A=$S/nmhda
cp -Rp "$A/NMHDA.kext" "$T/nmhda/"
[ -z "$VT" ] || cp -Rp "$S/vtplugin" "$T/"
(cd "$T/nmhda" && find NMHDA.kext -type f | LC_ALL=C sort | while read -r f; do shasum -a 256 "$f"; done) > "$T/nmhda/SHA256SUMS"   # k1_usb.sh checks it
cp "$S/DRIVER" "$S/FIRMA" "$T/"
# NMHDA is a Lilu plugin: check it against the OpenCore that will load it
D=$(diskutil list external physical | awk '/EFI|NO NAME/{print $NF; exit}'); [ -n "$D" ] || die "no veo la USB de OpenCore"
diskutil mount "$D" >/dev/null || die "no monta la USB"
V=$(diskutil info "$D" | sed -n 's/^ *Mount Point: *//p'); [ -d "$V/EFI/OC/Kexts" ] || die "en '$V' no está OpenCore"
NVG_EXTRA_KEXTS="$V/EFI/OC/Kexts" bash tools/check_paquete.sh "$T" || die "el paquete no pasa check_paquete"
(cd "$T" && find . -type f -path '*Contents/MacOS/*' | sort | while read -r f; do shasum -a 256 "$f"; done) > "$T/SHA256SUMS"
echo "REINICIO PASS $T ($(git rev-parse --short HEAD))"
echo "Sondas sin instalar (con el cerrojo de GPU): tools/tanda_final.sh sondas build/$N-usb build/independent/metal"
}
instalar() {
  NUEVO=${1:?N}; VUELTA=${2:?VUELTA}; shift 2
  N=$NUEVO; PAN=; SAF=; SAFMSG=; REC=
  for a in "$@"; do case "$a" in safari) SAF=1;; recuperar) REC=1;; hidpi) PAN="$PAN nvgfbhidpi=1";; hdr) PAN="$PAN nvgfbhdr=1";; sinpantalla) ;; vuelta) N=$VUELTA; PAN=;; *) uso;; esac; done
  [ "$N" = "$NUEVO" ] || { SAF=; REC=; }
  B=build/$N-usb; FB=/Library/Extensions/NVGFramebuffer.kext
[ -d $B/nvga ] && [ -d $B/nvgrm ] && [ -d $B/nvgfb/NVGFramebuffer.kext ] && [ -d $B/nmhda/NMHDA.kext ] || die "falta $X/$B o está incompleto"
for n in "$VUELTA" "$NUEVO"; do   # the package and the one "vuelta" needs
  [ $n = $N ] || [ $N = "$NUEVO" ] || continue
  P=build/$n-usb
  [ -d $P/nvgrm ] && [ -d $P/nvga ] && [ -d $P/nvgfb/NVGFramebuffer.kext ] && [ -d $P/nmhda/NMHDA.kext ] || die "falta $X/$P o está incompleto"
done
(cd $B && shasum -a 256 -c SHA256SUMS >/dev/null) || die "$B no coincide con su SHA256SUMS"
L=$HOME/xnu-nvg-work/.gpu-lock
BOOT=$(sysctl -n kern.boottime | sed 's/^{ sec = \([0-9]*\).*/\1/')
[ -d "$L" ] && [ "$(stat -f %m "$L")" -lt "$BOOT" ] && { echo "Cerrojo de antes de este arranque: $(cat "$L/owner" 2>/dev/null). Lo quito."; rm -rf "$L"; }
until mkdir "$L" 2>/dev/null; do
  echo "Esperando a que termine una prueba en la GPU: $(cat "$L/owner" 2>/dev/null) (aquí Ctrl+C no rompe nada)"; sleep 20
done
echo "instalar $N (Isaac, $(date '+%H:%M'))" > "$L/owner"
trap 'rm -rf "$L"' EXIT
sudo -v || die "sin sudo"
D=$(diskutil list external physical | awk '/EFI|NO NAME/{print $NF; exit}'); [ -n "$D" ] || die "no veo la USB"
diskutil mount "$D" >/dev/null || die "no monta la USB"
mnt() { V=$(diskutil info "$D" | sed -n 's/^ *Mount Point: *//p'); [ -f "$V/EFI/OC/config.plist" ]; }
remount() {   # what the stick holds, not what the cache holds
  sync; diskutil unmount "$D" >/dev/null 2>&1 || diskutil unmount force "$D" >/dev/null || die "no desmonta la USB"
  diskutil mount "$D" >/dev/null || die "no vuelve a montar la USB"
  mnt || die "tras remontar, en '$V' no está OpenCore"
}
sums() { (cd "$V/EFI" && find . -type f ! -name '._*' -exec shasum -a 256 {} + | LC_ALL=C sort -k 2); }
mnt || die "en '$V' no está OpenCore"
T="$V/EFI/prueba-escritura.$$"; M="prueba $$ $(date +%s)"
echo "$M" > "$T" || die "la USB no deja escribir"
remount; T="$V/EFI/prueba-escritura.$$"
[ "$(cat "$T" 2>/dev/null)" = "$M" ] || die "la USB NO guarda lo que se escribe; no se instaló nada"
rm -f "$T"
R=$HOME/xnu-nvg-work/efi-respaldo/$(date +%Y%m%d-%H%M%S); mkdir -p "$R" && cp -R "$V/EFI" "$R/" || die "no pude copiar la EFI al disco"
diff <(sums) <(cd "$R/EFI" && find . -type f ! -name '._*' -exec shasum -a 256 {} + | LC_ALL=C sort -k 2) >/dev/null || die "la copia de la EFI no coincide"
echo "Copia de la EFI de la USB en $R/EFI"
echo "Instalando $N. No lo cortes."
sudo tools/tanda_final.sh instalar $B || die "tanda_final"
AU=(); [ -d $B/nmhda ] && AU=(--nmhda "$B/nmhda")
# revcpu=0 (Isaac 24-dic): RestrictEvents' CPU name patch changes a loaded page of the dyld cache and apps die later
sudo kernel/k1/k1_usb.sh k1 $B/nvgrm --display $B/nvgdisplay "${AU[@]+"${AU[@]}"}" --with "nvgfbbpc=10 revcpu=0${PAN:+ $PAN}" "$V" || die "USB (k1_usb)"
sudo tools/install/b2_usb.sh "$V" || die "USB (b2_usb)"
sudo tools/vulkan-apps.sh --install || die "vulkan-apps"
# HDMI audio on by itself once the desktop is up (NMHDA stays inert at boot); validated by hand on reinicio26
if [ $N = $NUEVO ]; then sudo bash tools/install/nvg-audio.sh install || die "audio HDMI automático"
else sudo bash tools/install/nvg-audio.sh remove || die "quitar audio HDMI automático"; fi   # "vuelta": as it was
# with HDR: keep macOS from adding its own HDR10 mode (Settings > Displays); without it, take that setting away
case "$PAN " in *nvgfbhdr=1*) sudo bash tools/install/nvg-hdr-override.sh install || die "ajuste HDR del monitor";;
  *) sudo bash tools/install/nvg-hdr-override.sh remove >/dev/null;; esac
# Safari/WebKit copy of the bundle: optional, never fatal. "vuelta" removes it; a copy already there is refreshed.
S=metal/install/nvgmetal_safari.sh
if [ $N != $NUEVO ]; then sudo bash $S remove || SAFMSG="OJO: la copia para Safari no se pudo quitar (sudo $X/$S remove)"
elif [ -n "$SAF" ] || ! bash $S status | grep -q 'NVGMETAL_SAFARI off'; then
  sudo bash $S install || SAFMSG="OJO: el paso de Safari FALLÓ (mira arriba); lo demás sí quedó instalado"
fi
# recovery after a GPU fault comes on by default, the desktop included (nvg_device.c), so a new package needs no line: the old
# NVG_RECOVER=1 goes; a NVG_RECOVER=0 is Isaac's (xnvg ajustes recuperacion no) and stays, unless "recuperar" asks for it back.
# "vuelta" can end in a package from before the default (reinicio35 and older): there the line is written.
E=/Users/Shared/xnu-nvg/env.txt
if [ $N = $NUEVO ]; then
  Q='^NVG_RECOVER=1$'; [ -z "$REC" ] || Q='^NVG_RECOVER='
  if grep -q "$Q" $E 2>/dev/null; then sudo sed -i '' -e "/$Q/d" $E || die "env.txt"; fi
elif ! grep -q '^NVG_RECOVER=' $E 2>/dev/null; then
  sudo sh -c 'E=$1; mkdir -p "${E%/*}" && { [ ! -s "$E" ] || [ -z "$(tail -c1 "$E")" ] || echo >> "$E"; } && echo NVG_RECOVER=1 >> "$E"' sh $E || die "env.txt"
fi
[ -d ${E%/*}/live ] || mkdir -p ${E%/*}/live 2>/dev/null || sudo mkdir -p ${E%/*}/live || die "live/"   # the fault test's switch
if grep -q '^NVG_RECOVER=0' $E 2>/dev/null; then echo "env.txt: la recuperación tras un fallo de la tarjeta queda APAGADA (NVG_RECOVER=0; «recuperar» la devuelve)"
else echo "La recuperación tras un fallo de la tarjeta queda activada"; fi
# Black layers in WebKit apps (Strata, 25-dic): their graphics process cannot map NVGMetal, and with WebKit's accelerated
# drawing on the page's background shows empty. Off for every app of this user; a workaround, not the driver fix.
# Read at each app's start. "vuelta" puts back what was there before (kept in $WK_B).
WK=WebKitDebugAcceleratedDrawingEnabled; WK_B=$HOME/xnu-nvg-work/webkit-accel.antes
if [ $N = $NUEVO ]; then
  [ -f "$WK_B" ] || defaults read -g $WK > "$WK_B" 2>/dev/null || echo nada > "$WK_B"
  defaults write -g $WK -bool false && echo "WebKit: dibujo acelerado apagado para tus apps (rodeo de los cuadros negros; la vuelta lo restaura)"
elif [ -f "$WK_B" ]; then
  case "$(cat "$WK_B")" in 1) defaults write -g $WK -bool true;; 0) defaults write -g $WK -bool false;; *) defaults delete -g $WK 2>/dev/null;; esac
  rm -f "$WK_B"; echo "WebKit: ajuste de dibujo como estaba"
fi
echo "Comprobando lo instalado..."
mnt || die "la USB ya no está montada"
sums > "$R/escrito.sha256"
remount
sums > "$R/releido.sha256"
diff "$R/escrito.sha256" "$R/releido.sha256" || die "la USB NO guardó lo escrito (copia buena en $R/EFI)"
KX="nvgrm:XnuNvgRM nvgdisplay:NVGDisplay"; [ -d $B/nmhda ] && KX="$KX nmhda:NMHDA"
for k in $KX; do
  cmp -s "$B/${k%:*}/${k#*:}.kext/Contents/MacOS/${k#*:}" "$V/EFI/OC/Kexts/${k#*:}.kext/Contents/MacOS/${k#*:}" || die "${k#*:} de la USB no es el de $N"
done
cmp -s "$B/nvgfb/NVGFramebuffer.kext/Contents/MacOS/NVGFramebuffer" $FB/Contents/MacOS/NVGFramebuffer || die "el NVGFramebuffer instalado no es el de $N"
plutil -lint "$V/EFI/OC/config.plist" >/dev/null || die "config.plist de la USB no se lee"
grep -q 'nvgfbbpc=10' "$V/EFI/OC/config.plist" || die "config.plist sin nvgfbbpc=10"
for f in nvgfbhidpi=1 nvgfbhdr=1; do case " $PAN " in
  *" $f "*) grep -q "$f" "$V/EFI/OC/config.plist" || die "config.plist sin $f";;
  *) ! grep -q "$f" "$V/EFI/OC/config.plist" || die "config.plist lleva $f";;
esac; done
[ -s "$V/EFI/BOOT/BOOTx64.efi" ] && [ -s "$V/EFI/OC/OpenCore.efi" ] || die "falta el arranque de OpenCore en la USB"
echo "USB comprobada: $(wc -l < "$R/releido.sha256" | tr -d ' ') ficheros iguales tras remontar."
echo
echo "================  $N INSTALADO  ================"
echo "  AL PULSAR ENTER EL MAC SE REINICIA."
echo "  Cierra antes lo que no quieras perder. Arranca la USB (F12)."
[ -z "$SAFMSG" ] || echo "  $SAFMSG"
if [ $N = $NUEVO ]; then
  echo "  Si no hay imagen: arranca el disco, abre Terminal y pega:"
  echo "    $X/tools/reinicio.sh instalar $NUEVO $VUELTA vuelta"
  [ -z "$PAN" ] || echo "  (para quitar solo HiDPI y HDR: el mismo guion con sinpantalla en vez de vuelta)"
fi
echo "========================================================"
read -r -p "Enter para reiniciar (Ctrl+C para reiniciar más tarde) " _ || exit 0
rm -rf "$L"; trap - EXIT
sudo shutdown -r now
}
case "${1:-}" in
  compilar) shift; [ $# = 3 ] || uso; compilar "$@" ;;
  instalar) shift; [ $# -ge 2 ] || uso; instalar "$@" ;;
  *) uso ;;
esac
