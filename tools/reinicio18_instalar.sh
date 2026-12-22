#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# tools/reinicio18_instalar.sh: what Isaac runs (no sudo in front). Waits for the GPU lock, installs
# build/reinicio18-usb with 10-bit colour, and restarts only after Enter. Releases the lock on any exit.
set -u
[ "$(id -u)" != 0 ] || { echo "sin sudo delante: el guion lo pide"; exit 2; }
X=$(cd "$(dirname "$0")/.." && pwd -P); cd "$X" || exit 2
B=build/reinicio18-usb
die() { echo; echo "FALLÓ: $*. NO se reinicia. Pega las últimas líneas."; exit 1; }
[ -d $B/nvgrm ] && [ -d $B/nvga ] || die "falta $X/$B"
L=$HOME/xnu-nvg-work/.gpu-lock
until mkdir "$L" 2>/dev/null; do
  echo "Esperando a que termine una prueba en la GPU: $(cat "$L/owner" 2>/dev/null) (aquí Ctrl+C no rompe nada)"; sleep 20
done
echo "instalar reinicio18 (Isaac, $(date '+%H:%M'))" > "$L/owner"
trap 'rm -rf "$L"' EXIT
sudo -v || die "sin sudo"
D=$(diskutil list external physical | awk '/EFI|NO NAME/{print $NF; exit}'); [ -n "$D" ] || die "no veo la USB"
diskutil mount "$D" >/dev/null || die "no monta la USB"
V=$(diskutil info "$D" | sed -n 's/^ *Mount Point: *//p'); [ -f "$V/EFI/OC/config.plist" ] || die "en '$V' no está OpenCore"
echo "Instalando. No lo cortes."
sudo tools/tanda_final.sh instalar $B || die "tanda_final"
sudo kernel/k1/k1_usb.sh k1 $B/nvgrm --display $B/nvgdisplay --with "nvgfbbpc=10" "$V" || die "USB (k1_usb)"
sudo tools/install/b2_usb.sh "$V" || die "USB (b2_usb)"
sudo tools/vulkan-apps.sh --install || die "vulkan-apps"
sync
echo
echo "================  reinicio18 INSTALADO  ================"
echo "  AL PULSAR ENTER EL MAC SE REINICIA."
echo "  Cierra antes lo que no quieras perder. Arranca la USB (F12)."
echo "========================================================"
read -r -p "Enter para reiniciar (Ctrl+C para reiniciar más tarde) " _ || exit 0
rm -rf "$L"; trap - EXIT
sudo shutdown -r now
