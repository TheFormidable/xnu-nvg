#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# tools/reinicio.sh: the one script for a reboot's tanda (replaces the per-reboot reinicioN*.sh). N is a name such as
# reinicio24; the packages live in build/N-usb.
#   tools/reinicio.sh compilar N BASE COMMIT   on the Mac that has BASE installed (built from COMMIT): build what N
#        changes into build/N-usb. No sudo, no GPU, nothing is installed.
#        If NVGVideo changed, its VideoToolbox plug-in goes in too, and BASE keeps the installed one for "vuelta".
#   tools/reinicio.sh probar N VUELTA   build the test collections of N and VUELTA as the install does (asks sudo's
#        password; installs nothing, writes nothing on the stick)
#   tools/reinicio.sh instalar N VUELTA [safari] [hidpi] [sinhdr] [hdr] [captura] [recuperar] [vuelta]   what Isaac runs (no sudo in front):
#        installs N with HiDPI off ("hidpi" turns it on) and HDR on where the monitor takes it ("sinhdr" off); restarts only after Enter; "vuelta" puts VUELTA back.
#        Works from a boot of the internal disk with the OpenCore stick plugged in.
set -u
[ "$(id -u)" != 0 ] || { echo "sin sudo delante: el guion lo pide"; exit 2; }
X=$(cd "$(dirname "$0")/.." && pwd -P); cd "$X" || exit 2
uso() { sed -n '3,12p' "$0" | sed 's/^# \{0,1\}//'; exit 2; }
die() { echo; echo "FALLÓ: $*. NO se reinicia. Pega las últimas líneas."; exit 1; }
compilar() {
  set -euo pipefail
  N=${1:?N}; BN=${2:?BASE}; INSTALLED=${3:?COMMIT}
  BASE=$X/build/$BN-usb; S=$X/build/tanda-$N; T=$X/build/$N-usb
[ -d "$BASE/nvgrm" ] && [ -d "$BASE/nvgdisplay" ] && [ -d "$BASE/nvga" ] && [ -d "$BASE/nvgfb" ] || die "falta $BASE (nvgrm, nvgdisplay, nvga, nvgfb)"
git cat-file -e "$INSTALLED^{commit}" 2>/dev/null || die "falta el commit $INSTALLED (git fetch)"
git merge-base --is-ancestor "$INSTALLED" HEAD 2>/dev/null || die "el checkout no lleva $INSTALLED (git pull)"
ch=$(git diff --name-only "$INSTALLED" -- metal/video ':!*.md')
VT=; P=/Library/Video/Plug-Ins/NVGVideoDecoder.bundle   # the decoder is also inside NVGMetal.bundle
if [ -n "$ch" ] && [ -d "$P" ]; then
  VT=1; [ -d "$BASE/vtplugin" ] || { mkdir -p "$BASE/vtplugin" && cp -Rp "$P" "$BASE/vtplugin/" || die "no pude guardar $P en $BASE"; }
fi
rm -rf "$S"
DRV=$(cat "$BASE/DRIVER")
# the vendor files BASE carries plus the ones Frame Generation and Smooth Motion add (make_bundle.sh only asks
# whether each name exists here, so empty files are enough)
ADD="libnvidia-ngx-dlssg.so.310.9.16 libnvidia-present.so.$DRV libstdc++.so.6 libgcc_s.so.1"   # last two: NvAPI
bash tools/cuda-toolkit.sh "$X/vendor-local/$DRV" gccrt || die "no pude traer libstdc++ y libgcc_s (NvAPI)"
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
rm -rf "$T"; mkdir -p "$T"
cp -cRp "$S/nvgrm" "$S/nvgdisplay" "$S/nvga" "$S/nvgfb" "$S/nvgmetal" "$S/nvggl" "$S/hda" "$T/"
[ -z "$VT" ] || cp -Rp "$S/vtplugin" "$T/"
cp "$S/DRIVER" "$S/FIRMA" "$T/"
git rev-parse HEAD > "$T/COMMIT"   # what was built: "instalar" records it and "xnvg cuda" fetches it
# check the package against the OpenCore that will load it
D=$(diskutil list external physical | awk '/EFI|NO NAME/{print $NF; exit}'); [ -n "$D" ] || die "no veo la USB de OpenCore"
diskutil mount "$D" >/dev/null || die "no monta la USB"
V=$(diskutil info "$D" | sed -n 's/^ *Mount Point: *//p'); [ -d "$V/EFI/OC/Kexts" ] || die "en '$V' no está OpenCore"
NVG_EXTRA_KEXTS="$V/EFI/OC/Kexts" bash tools/check_paquete.sh "$T" || die "el paquete no pasa check_paquete"
(cd "$T" && find . -type f -path '*Contents/MacOS/*' | sort | while read -r f; do shasum -a 256 "$f"; done) > "$T/SHA256SUMS"
echo "REINICIO PASS $T ($(git rev-parse --short HEAD))"
echo "Sondas sin instalar (con el cerrojo de GPU): tools/tanda_final.sh sondas build/$N-usb build/independent/metal"
}
colecciones() {   # the collections the install would build, test only (root: kmutil skips kexts root does not own)
  sudo kernel/accel/kext/install_auxkc.sh check "$1/nvga" || die "$1: la colección con NVGAccelerator no enlaza; no se instaló nada"
  sudo kernel/nvgfb/mac/aux_nvgfb.sh check "$1/nvgfb/NVGFramebuffer.kext" || die "$1: la colección con NVGFramebuffer no enlaza; no se instaló nada"
}
probar() {
  local n d v   # check_paquete resolves NMHDA's Lilu against the OpenCore of the stick
  d=$(diskutil list external physical | awk '/EFI|NO NAME/{print $NF; exit}'); [ -n "$d" ] || die "no veo la USB"
  diskutil mount "$d" >/dev/null || die "no monta la USB"
  v=$(diskutil info "$d" | sed -n 's/^ *Mount Point: *//p'); export NVG_EXTRA_KEXTS="$v/EFI/OC/Kexts"
  for n in "$1" "$2"; do
    (cd build/$n-usb && shasum -a 256 -c SHA256SUMS >/dev/null) || die "build/$n-usb no coincide con su SHA256SUMS"
    bash tools/check_paquete.sh build/$n-usb || die "$n no pasa check_paquete"
    colecciones build/$n-usb
  done
  echo; echo "PRUEBA PASS: $1 y $2 (la vuelta) enlazan en este Mac. No se instaló nada."
}
kext_on() {   # kext_on CONFIG BUNDLE [true|false]: print the Enabled of its Kernel > Add entry, or set it
  local i=0 b PB=/usr/libexec/PlistBuddy
  while b=$($PB -c "Print :Kernel:Add:$i:BundlePath" "$1" 2>/dev/null); do
    if [ "$b" = "$2" ]; then
      if [ $# = 3 ]; then $PB -c "Set :Kernel:Add:$i:Enabled $3" "$1"; else $PB -c "Print :Kernel:Add:$i:Enabled" "$1"; fi
      return
    fi
    i=$((i+1))
  done
}
instalar() {
  NUEVO=${1:?N}; VUELTA=${2:?VUELTA}; shift 2
  N=$NUEVO; PAN=; SAF=; SAFMSG=; REC=
  for a in "$@"; do case "$a" in safari) SAF=1;; recuperar) REC=1;; hidpi) PAN="$PAN nvgfbhidpi=1";; hdr) PAN="$PAN nvgfbhdr=1";; captura) PAN="$PAN nvgapounlocked=1";; sinhdr|sinpantalla) PAN="$PAN nvgfbhdr=0";; vuelta) N=$VUELTA; PAN=; VIEJO=1;; *) uso;; esac; done
  # desde cand15 el driver trae 10 bits, HDR y captura sin boot-arg; "hdr" y "captura" solo hacen falta para volver a un paquete anterior
  BPC=; [ -z "${VIEJO:-}" ] || BPC="nvgfbbpc=10 "
  [ "$N" = "$NUEVO" ] || { SAF=; REC=; }
  B=build/$N-usb; FB=/Library/Extensions/NVGFramebuffer.kext
[ -d $B/nvga ] && [ -d $B/nvgrm ] && [ -d $B/nvgfb/NVGFramebuffer.kext ] && [ -d $B/hda/VoodooHDA.kext -o -d $B/nmhda/NMHDA.kext ] || die "falta $X/$B o está incompleto"
for n in "$VUELTA" "$NUEVO"; do   # the package and the one "vuelta" needs
  [ $n = $N ] || [ $N = "$NUEVO" ] || continue
  P=build/$n-usb
  [ -d $P/nvgrm ] && [ -d $P/nvga ] && [ -d $P/nvgfb/NVGFramebuffer.kext ] && [ -d $P/hda/VoodooHDA.kext -o -d $P/nmhda/NMHDA.kext ] || die "falta $X/$P o está incompleto"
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
echo "Probando las colecciones de arranque antes de tocar nada..."
colecciones $B
# "vuelta" must boot what booted before: k1_usb turns a Tahoe-only SimpleHDA on, so its state from before is kept
SH_B=$HOME/xnu-nvg-work/simplehda.antes; C=$V/EFI/OC/config.plist
if [ $N = $NUEVO ] && [ ! -f "$SH_B" ]; then kext_on "$C" SimpleHDA.kext > "$SH_B"; fi
# the same package as the one booted (adding or removing hdr/hidpi): nothing new to watch, the fan helper stays on
MISMO=; u=$(dwarfdump --uuid $B/nvga/NVGAccelerator.kext/Contents/MacOS/NVGAccelerator 2>/dev/null | awk '{print $2; exit}')
[ -n "$u" ] && kextstat -l -b com.theformidable.xnu-nvg.NVGAccelerator 2>/dev/null | grep -q "$u" && MISMO=1
echo "Instalando $N. No lo cortes."
sudo tools/tanda_final.sh instalar $B || die "tanda_final"
AU=(); [ -d $B/nmhda ] && AU=(--nmhda "$B/nmhda"); [ -d $B/hda ] && AU=(--hda "$B/hda")
# revcpu=0 (Isaac 24-dic): RestrictEvents' CPU name patch changes a loaded page of the dyld cache and apps die later
sudo kernel/k1/k1_usb.sh k1 $B/nvgrm --display $B/nvgdisplay "${AU[@]+"${AU[@]}"}" --with "${BPC}revcpu=0${PAN:+ $PAN}" "$V" || die "USB (k1_usb)"
sudo tools/install/b2_usb.sh "$V" || die "USB (b2_usb)"
if [ $N != $NUEVO ] && [ -s "$SH_B" ]; then
  kext_on "$C" SimpleHDA.kext "$(cat "$SH_B")" && rm -f "$SH_B" || die "USB (SimpleHDA como antes)"
fi
sudo tools/vulkan-apps.sh --install || die "vulkan-apps"
# NMHDA packages only: audio on by itself once the desktop is up (it stays inert at boot). VoodooHDA needs nothing
if [ -d $B/nmhda ]; then sudo bash tools/install/nvg-audio.sh install || die "audio HDMI automático"
else sudo bash tools/install/nvg-audio.sh remove || die "quitar audio HDMI automático"; fi
# HDR is on unless nvgfbhdr=0: keep macOS from adding its own HDR10 mode (Settings > Displays); off, take that setting away
case "$PAN " in *nvgfbhdr=0*) sudo bash tools/install/nvg-hdr-override.sh remove >/dev/null;;
  *) sudo bash tools/install/nvg-hdr-override.sh install || die "ajuste HDR del monitor";; esac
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
KX="nvgrm:XnuNvgRM nvgdisplay:NVGDisplay"; [ -d $B/nmhda ] && KX="$KX nmhda:NMHDA"; [ -d $B/hda ] && KX="$KX hda:VoodooHDA"
for k in $KX; do
  e=${k#*:}; [ $e != VoodooHDA ] || e=VoodooHDA_BL
  cmp -s "$B/${k%:*}/${k#*:}.kext/Contents/MacOS/$e" "$V/EFI/OC/Kexts/${k#*:}.kext/Contents/MacOS/$e" || die "${k#*:} de la USB no es el de $N"
done
cmp -s "$B/nvgfb/NVGFramebuffer.kext/Contents/MacOS/NVGFramebuffer" $FB/Contents/MacOS/NVGFramebuffer || die "el NVGFramebuffer instalado no es el de $N"
plutil -lint "$V/EFI/OC/config.plist" >/dev/null || die "config.plist de la USB no se lee"
[ -z "$BPC" ] || grep -q 'nvgfbbpc=10' "$V/EFI/OC/config.plist" || die "config.plist sin nvgfbbpc=10"
for f in nvgfbhidpi=1 nvgfbhdr=1 nvgfbhdr=0 nvgapounlocked=1; do case " $PAN " in
  *" $f "*) grep -q "$f" "$V/EFI/OC/config.plist" || die "config.plist sin $f";;
  *) ! grep -q "$f" "$V/EFI/OC/config.plist" || die "config.plist lleva $f";;
esac; done
[ -s "$V/EFI/BOOT/BOOTx64.efi" ] && [ -s "$V/EFI/OC/OpenCore.efi" ] || die "falta el arranque de OpenCore en la USB"
echo "USB comprobada: $(wc -l < "$R/releido.sha256" | tr -d ' ') ficheros iguales tras remontar."
echo
echo "================  $N INSTALADO  ================"
# what "xnvg estado" shows as installed (xnvg instalar keeps its own record; the newer of the two wins)
sudo sh -c 'mkdir -p "$1" && printf "fecha=%s\ndir=%s\nversion=%s\n" "$2" "$3" "$4" > "$1/reinicio.txt"' sh "/Library/Application Support/xnu-nvg" \
  "$(date '+%F %R')" "$X/$B" "$(cat $B/COMMIT 2>/dev/null || git -C "$X" rev-parse --short HEAD)" || echo "  (no pude anotar lo instalado)"
[ ! -L /usr/local/bin/xnvg ] || sudo ln -sfn "$X/tools/xnvg" /usr/local/bin/xnvg   # the xnvg of what was installed, not of an old tree
echo "  AL PULSAR ENTER EL MAC SE REINICIA."
echo "  Cierra antes lo que no quieras perder. Arranca la USB (F12)."
[ -z "$SAFMSG" ] || echo "  $SAFMSG"
if [ $N = $NUEVO ]; then
  echo "  Si no hay imagen: arranca el disco, abre Terminal y pega:"
  echo "    $X/tools/reinicio.sh instalar $NUEVO $VUELTA vuelta"
  [ -z "$PAN" ] || echo "  (para quitar solo HiDPI, HDR y captura: el mismo guion con sinpantalla en vez de vuelta)"
fi
# NVMetrics' fan helper (a root service that talks to the card) stays on across a new package: it used to be disabled
# for the first boot and only the tanda enabled it again, so without the tanda the Mac ran without its fan curve
# (30-31 dic). It writes nothing when it cannot reach the card. enable also undoes an earlier disable.
FAN=org.nvmetrics.nvg.fan
if [ -f /Library/LaunchDaemons/$FAN.plist ]; then
  sudo launchctl enable system/$FAN && echo "  Ayudante de ventiladores: arranca solo tras el reinicio." \
    || echo "  OJO: no pude activar el ayudante de ventiladores ($FAN)"
fi
echo "========================================================"
read -r -p "Enter para reiniciar (Ctrl+C para reiniciar más tarde) " _ || exit 0
rm -rf "$L"; trap - EXIT
sudo shutdown -r now
}
case "${1:-}" in
  compilar) shift; [ $# = 3 ] || uso; compilar "$@" ;;
  probar) shift; [ $# = 2 ] || uso; probar "$@" ;;
  instalar) shift; [ $# -ge 2 ] || uso; instalar "$@" ;;
  *) uso ;;
esac
