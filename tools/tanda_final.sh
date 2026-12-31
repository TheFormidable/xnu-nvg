#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Tanda final: everything that needs a reboot or a logout, in one go (Isaac 15-dic: one reboot, the other threads are not held).
#   sudo tools/tanda_final.sh instalar [DIR]   installs every piece found in DIR (default build/final), then: reboot into K1
#        DIR/nvga/            NVGAccelerator (install_auxkc.sh OUT_DIR)
#        DIR/nvgfb/NVGFramebuffer.kext
#        DIR/nvgmetal/NVGMetal.bundle
#        DIR/nvggl/NVGGL.bundle + its dylibs   (nvggl_install.sh install, then apps with no overrides; boot publish)
#        DIR/vtplugin/NVGVideoDecoder.bundle   (/Library/Video/Plug-Ins, the old one kept)
#        DIR/nvgrm/ [DIR/nvgdisplay/]          XnuNvgRM on the OpenCore stick (k1_usb.sh k1), K1 boot-args of K1-PLAN
#        [DIR/hda/]                           VoodooHDA (NVIDIA HDMI/DP audio) on the stick
#      Each installer's restore line goes to DIR/vuelta-atras.txt; the log to DIR/instalar.log.
#   tools/tanda_final.sh parpadeo a|b|ab|off   flicker switches LIVE, no logout (nvg_live.h): a = NVG_P3_GEN=0,
#        b = NVG_BRIDGE_AFTER_P3=0. Effect within a second, WindowServer included.
#   tools/tanda_final.sh pruebas               after the reboot: every check, automatic (no sudo, no Enter), TODO BIEN or FALLOS
#   tools/tanda_final.sh pruebas --larga       long versions, and first tools/k1_diario.sh (sudo, steps by hand, sleep)
#   tools/tanda_final.sh pruebas --solo NN..   only those tools/tanda checks (e.g. 50), without k1_diario
#   tools/tanda_final.sh sondas DIR          GPU probes against the bundle built in DIR (e.g. build/independent/metal), no install
#   tools/tanda_final.sh apps [ESCENAS]        PÍXELES de apps reales en pantalla (tools/pixeles/apps_pixeles.sh), lo lanza Isaac
#   sudo tools/tanda_final.sh vuelta-atras [DIR]   runs every restore of DIR/vuelta-atras.txt (reboot after)
set -u
X=$(cd "$(dirname "$0")/.." && pwd)
DIR=${2:-$X/build/final}
L=${NVG_SHARED:-/Users/Shared/xnu-nvg}/live
usb_efi() {   # the OpenCore stick's partition: named EFI, or else (22-dic: the FAT lost its name, "NO NAME") the external one with OpenCore on it
  local d v
  [ -z "${XNVG_EFI_DEV:-}" ] || { echo "$XNVG_EFI_DEV"; return; }   # tools/xnvg: OpenCore on the startup disk
  d=$(diskutil list external physical | awk '/EFI/{print $NF; exit}'); [ -n "$d" ] && { echo "$d"; return; }
  for d in $(diskutil list external physical | awk '$NF ~ /^disk[0-9]+s[0-9]+$/{print $NF}'); do
    diskutil mount "$d" >/dev/null 2>&1 || continue
    v=$(diskutil info "$d" | sed -n 's/^ *Mount Point: *//p')
    [ -f "$v/EFI/OC/config.plist" ] && { echo "$d"; return; }
  done
}
case "${1:-}" in
instalar)
  [ "$(id -u)" = 0 ] || { echo "con sudo"; exit 2; }
  [ -d "$DIR" ] || { echo "no existe $DIR"; exit 2; }
  if [ -d "$DIR/nvgrm" ]; then   # the stick first: check_paquete resolves NMHDA's Lilu against the OpenCore that will load it
    D=$(usb_efi); [ -n "$D" ] || { echo "FALLO: no hay USB OpenCore"; exit 1; }
    diskutil mount "$D" >/dev/null; V=$(diskutil info "$D" | sed -n 's/^ *Mount Point: *//p')
    [ -d "$V/EFI/OC/Kexts" ] || { echo "FALLO: $D montada en '$V' sin EFI/OC/Kexts"; exit 1; }
    export NVG_EXTRA_KEXTS="$V/EFI/OC/Kexts"
  fi
  # before touching anything: kext symbols, +x, one NVIDIA version (what failed in reinicio15)
  if [ -f "$X/tools/check_paquete.sh" ]; then bash "$X/tools/check_paquete.sh" "$DIR" || { echo "FALLO: el paquete no pasa tools/check_paquete.sh; no se instala nada"; exit 1; }; fi
  LOG=$DIR/instalar.log; R=$DIR/vuelta-atras.txt; : > "$LOG"; [ -f "$R" ] || : > "$R"   # a retry keeps the earlier restores
  step() { echo "== $1"; shift; "$@" 2>&1 | tee -a "$LOG"; local rc=${PIPESTATUS[0]}; [ "$rc" = 0 ] || { echo "FALLO ($rc): nada más se instala; vuelta atrás: sudo \"$0\" vuelta-atras \"$DIR\""; exit 1; }; }
  restores() { { cat "$R"; grep -Eo "(/Library/Application Support/[^\"' ]*restore\.sh)" "$LOG"; } | awk '!v[$0]++' > "$R.tmp"; mv "$R.tmp" "$R"; }   # install order
  trap restores EXIT   # a step that fails halfway still leaves the way back written
  [ -d "$DIR/nvga" ] && step NVGA "$X/kernel/accel/kext/install_auxkc.sh" install "$DIR/nvga"
  [ -d "$DIR/nvgfb/NVGFramebuffer.kext" ] && step NVGFB bash "$X/kernel/nvgfb/mac/aux_nvgfb.sh" install "$DIR/nvgfb/NVGFramebuffer.kext"
  [ -d "$DIR/nvgmetal/NVGMetal.bundle" ] && step NVGMetal "$X/metal/install/nvgmetal_install.sh" install "$DIR/nvgmetal/NVGMetal.bundle"
  if [ -d "$DIR/nvggl/NVGGL.bundle" ]; then   # with libnvggl_nv.dylib and libnvg_vulkan.dylib beside it (build_nvggl_macos.sh)
    B="/Library/Application Support/xnu-nvg/nvggl-previo-$(date -u +%Y%m%dT%H%M%SZ)"; mkdir -p "$B/root"
    G=/Library/GPUBundles; PL=/Library/LaunchDaemons/com.theformidable.xnu-nvg.nvggl-publish.plist
    NVGGL_FILES="$G/NVGGL.bundle $G/Library/GPUBundles/NVGGL $G/Library/GPUBundles/NVGGL.apps $G/Library/GPUBundles/libnvggl_nv.dylib $G/Library/GPUBundles/libnvg_vulkan.dylib /Library/Application%Support/xnu-nvg/nvggl_publish $PL"
    { echo '#!/bin/sh'; echo "B=\"$B/root\""; echo "launchctl bootout system/com.theformidable.xnu-nvg.nvggl-publish 2>/dev/null"
      for f in $NVGGL_FILES; do f=${f//\%/ }; echo "rm -rf \"$f\""
        if [ -e "$f" ] || [ -L "$f" ]; then mkdir -p "$B/root$(dirname "$f")"; cp -RPp "$f" "$B/root$f"; echo "cp -RPp \"\$B$f\" \"$f\""; fi; done
      echo "[ ! -f \"$PL\" ] || launchctl bootstrap system \"$PL\""; echo "exit 0"; } > "$B/restore.sh"
    chmod +x "$B/restore.sh"; echo "nvggl backup: $B/restore.sh" >> "$LOG"
    step NVGGL "$X/gl/gld/nvggl/nvggl_install.sh" install "$DIR/nvggl/NVGGL.bundle"
    step NVGGL-apps "$X/gl/gld/nvggl/nvggl_install.sh" apps   # no overrides: NVIDIA's GL for every app but system processes
    rm -f /Library/GPUBundles/Library/GPUBundles/libnvggl_nv-dev.dylib
  fi
  if [ -d "$DIR/vtplugin/NVGVideoDecoder.bundle" ]; then
    P=/Library/Video/Plug-Ins; B="/Library/Application Support/xnu-nvg/vtplugin-$(date -u +%Y%m%dT%H%M%SZ)"
    mkdir -p "$P" "$B"; [ -d "$P/NVGVideoDecoder.bundle" ] && cp -R "$P/NVGVideoDecoder.bundle" "$B/"
    printf '#!/bin/sh\nrm -rf "%s/NVGVideoDecoder.bundle"; [ -d "%s/NVGVideoDecoder.bundle" ] && cp -R "%s/NVGVideoDecoder.bundle" "%s/"\n' "$P" "$B" "$B" "$P" > "$B/restore.sh"
    chmod +x "$B/restore.sh"; echo "vtplugin backup: $B/restore.sh" >> "$LOG"
    step NVGVideo cp -R "$DIR/vtplugin/NVGVideoDecoder.bundle" "$P/"
    rm -rf "$P/NVGVideoDecoder.bundle.tmp"; [ -d "$P/NVGVideoDecoder.bundle" ] || { echo "FALLO vtplugin"; exit 1; }
  fi
  if [ -d "$DIR/nvgrm" ]; then
    D=$(usb_efi); [ -n "$D" ] || { echo "FALLO: no hay USB OpenCore"; exit 1; }
    diskutil mount "$D" >/dev/null; V=$(diskutil info "$D" | sed -n 's/^ *Mount Point: *//p')
    DSP=(); [ -d "$DIR/nvgdisplay" ] && DSP=(--display "$DIR/nvgdisplay")
    [ -d "$DIR/nmhda" ] && DSP+=(--nmhda "$DIR/nmhda")   # packages built before VoodooHDA
    [ -d "$DIR/hda" ] && DSP+=(--hda "$DIR/hda")         # NVIDIA HDMI/DP audio (VoodooHDA)
    [ -f "$DIR/AMFI-OFF" ] && DSP+=(--amfioff)   # ad hoc signed tanda (tools/compilar.sh without a B2 chain): AMFI off
    [ -f "$DIR/BOOT-WITH" ] && DSP+=(--with "$(cat "$DIR/BOOT-WITH")")   # optional boot-args (xnvg: HiDPI, HDR10)
    step USB "$X/kernel/k1/k1_usb.sh" k1 "$DIR/nvgrm" "${DSP[@]}" "$V"
    "$X/kernel/k1/k1_usb.sh" status "$V" | tee -a "$LOG"
    echo "USB: volver al anterior = $X/kernel/k1/k1_usb.sh k1 <nvgrm anterior> ... (copia de config.plist junto al original)" >> "$R"
  fi
  restores; bash "$X/tools/install/nvg-compartida.sh" "${L%/live}" || { echo "FALLO carpeta compartida"; exit 1; }
  E=${L%/live}/env.txt   # an env NAME=0 holds a live switch on for good: the flicker switches go live only
  [ -f "$E" ] && { sed -i '' -e '/^NVG_P3_GEN=/d' -e '/^NVG_BRIDGE_AFTER_P3=/d' "$E"; echo "env.txt: $(tr '\n' ' ' < "$E")"; }
  if [ -d "$DIR/nvga" ] || [ -d "$DIR/nvgfb" ] || [ -d "$DIR/nvgrm" ]; then nx="Reinicia y arranca la USB (F12)."
  else nx="Sin reinicio: vuelve a abrir las apps (WindowServer toma el bundle nuevo en el próximo arranque)."; fi
  echo; echo "TANDA INSTALADA. $nx Vuelta atrás: sudo \"$0\" vuelta-atras \"$DIR\""; cat "$R" ;;
parpadeo)
  mkdir -p "$L" || exit 2
  rm -f "$L/NVG_P3_GEN=0" "$L/NVG_BRIDGE_AFTER_P3=0"
  case "${2:-}" in a) touch "$L/NVG_P3_GEN=0";; b) touch "$L/NVG_BRIDGE_AFTER_P3=0";; ab) touch "$L/NVG_P3_GEN=0" "$L/NVG_BRIDGE_AFTER_P3=0";; off) ;;
    *) echo "parpadeo a|b|ab|off"; exit 2;; esac
  echo "parpadeo ${2}: $(ls "$L" | tr '\n' ' ') (efecto en 1 s, sin cerrar sesión)" ;;
pruebas)   # after the reboot: the automatic checks; on-screen apps are Isaac's (--larga: k1_diario)
  git -C "$X" pull -q --ff-only origin claude/nvga-24H241 2>/dev/null || echo "(sin pull: se usan los scripts locales)"   # the threads' latest checks
  R=$X/k1-results/tanda-$(date +%Y%m%d-%H%M%S); mkdir -p "$R" || exit 2
  if [ "${2:-}" = --solo ]; then   # only these tools/tanda checks, without k1_diario: what failed, again
    [ $# -ge 3 ] || { echo "pruebas --solo NN [NN ...]"; exit 2; }
    "$X/tools/tanda/run.sh" "$R" "${@:3}"; exit $?
  fi
  if [ "${2:-}" = --larga ]; then export NVG_TANDA_LARGA=1; "$X/tools/k1_diario.sh" "${@:3}" 2>&1 | tee "$R/diario.out"; fi
  exec "$X/tools/tanda/run.sh" "$R" ;;
sondas)   # the NVGMetal GPU probes (40, 46, 50) against a BUILT bundle, nothing installed (not validated on the Mac yet)
  [ -n "${2:-}" ] || { echo "sondas BUILD_DIR [PROBES_DIR]"; exit 2; }
  d=$(cd "$2" 2>/dev/null && pwd) || { echo "no existe $2"; exit 2; }
  B=; for c in "$d/install/NVGMetal.bundle" "$d/nvgmetal/NVGMetal.bundle" "$d/NVGMetal.bundle"; do [ -d "$c" ] && { B=$c; break; }; done
  [ -n "$B" ] || { echo "sin NVGMetal.bundle en $d"; exit 2; }
  R=$X/k1-results/sondas-$(date +%Y%m%d-%H%M%S)
  echo "bundle: $B"
  NVGMETAL_BUNDLE=$B NVG_TANDA_PROBES=${3:-$d} "$X/tools/tanda/run.sh" "$R" 40 46 50 ;;
apps)   # pixels of real apps on screen (Isaac launches it: it opens windows)
  exec "$X/tools/pixeles/apps_pixeles.sh" "${@:2}" ;;
vuelta-atras)
  [ "$(id -u)" = 0 ] || { echo "con sudo"; exit 2; }
  [ ! -f "$X/metal/install/nvgmetal_safari.sh" ] || bash "$X/metal/install/nvgmetal_safari.sh" remove   # the optional Safari copy (reinicio21 safari); no-op without it
  [ -f "$DIR/vuelta-atras.txt" ] || { echo "nada que deshacer en $DIR"; exit 0; }
  f=0   # newest first: each restore puts back the state its own installer found
  # DIR may be a folder any process of the user can write: only the restores the installers keep under /Library run
  while IFS= read -r s <&3; do
    case "$s" in *..*) ok=;; "/Library/Application Support/xnu-nvg/"*|"/Library/Application Support/xnu-nvg-backup-"*) ok=1;; *) ok=;; esac   # the second: NVGA's (install_auxkc.sh)
    [ -n "$ok" ] || { echo "FALLO: no se ejecuta $s (no es una vuelta atrás de xnu-nvg)"; f=1; continue; }
    echo "== $s"; "$s" || { echo "FALLO: $s"; f=1; }
  done 3< <(grep '/restore\.sh$' "$DIR/vuelta-atras.txt" | awk '{a[NR]=$0} END{for(i=NR;i>0;i--)print a[i]}')
  [ $f = 0 ] || { echo "Vuelta atrás incompleta."; exit 1; }
  mv -f "$DIR/vuelta-atras.txt" "$DIR/vuelta-atras.hecha.txt"; echo "Hecho. Reinicia." ;;
*) sed -n '3,19p' "$0"; exit 2 ;;
esac
