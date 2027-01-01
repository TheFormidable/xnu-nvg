#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# segundo_plano.sh: macOS ends a .pkg's script after 600 seconds and erases its working folder. What can take longer
# (a slow download, CUDA) is finished here, by launchd, and a window says when it is done. A restart does not lose it.
#   poner cuda              (root, from tools/xnvg) sets CUDA up
#   poner descarga DIR      (root, from tools/xnvg) ends the download of NVIDIA's .run for the package DIR
#   quitar                  (root) stops it and removes it
#   activo                  0 if there is one
#   trabajo cuda|descarga   what launchd runs
set -u
X=$(cd "$(dirname "$0")/../.." && pwd -P)
S=${XNVG_S:-/Library/Application Support/xnu-nvg}; L=com.theformidable.xnu-nvg.segundo-plano
P=${XNVG_DAEMONS:-/Library/LaunchDaemons}/$L.plist; W=$S/segundo-plano; LOG=${XNVG_LOG:-/var/log/xnu-nvg-segundo-plano.log}

quien() { stat -f %Su /dev/console 2>/dev/null || echo root; }
ventana() { # TEXT: to the person at the screen; waits for the one who is not there yet (after a restart)
  local u; while u=$(quien); [ "$u" = root ] || [ "$u" = _mbsetupuser ]; do sleep "${XNVG_PAUSA:-10}"; done
  launchctl asuser "$(id -u "$u")" sudo -u "$u" osascript -e "display dialog \"$1\" with title \"xnu-nvg\" buttons {\"Aceptar\"} default button 1" >/dev/null 2>&1 || true
}
quitar() { launchctl bootout "system/$L" >/dev/null 2>&1; rm -f "$P"; rm -rf "$W"; }
poner() {
  local script=$X/tools/install/segundo_plano.sh; quitar
  if [ "$1" = descarga ]; then   # a copy: Installer may take the package away when its script fails
    script=$W/tools/install/segundo_plano.sh
    mkdir -p "$W/tools/install" "$W/paquete" && cp "$0" "$script" && cp "$X/tools/nvidia.sh" "$W/tools/" && cp "$2/NVIDIA.env" "$2/NVIDIA.sha256" "$W/paquete/" || return 1
  fi
  cat > "$P" <<PL || return 1
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>Label</key><string>$L</string>
<key>ProgramArguments</key><array><string>/bin/bash</string><string>$script</string><string>trabajo</string><string>$1</string></array>
<key>RunAtLoad</key><true/>
<key>WorkingDirectory</key><string>/</string>
<key>StandardOutPath</key><string>$LOG</string>
<key>StandardErrorPath</key><string>$LOG</string>
</dict></plist>
PL
  chmod 644 "$P"; launchctl bootstrap system "$P" || { rm -f "$P"; return 1; }
}
trabajo() {
  local i m u orden
  command -v caffeinate >/dev/null 2>&1 && caffeinate -i -w $$ &
  case "$1" in
    cuda) orden=("$X/tools/xnvg" cuda)
      while u=$(quien); [ "$u" = root ] || [ "$u" = _mbsetupuser ]; do sleep "${XNVG_PAUSA:-10}"; done ;;   # it is set up in the person's folder
    descarga) orden=(/bin/bash "$X/tools/nvidia.sh" descargar "$X/paquete") ;;
    *) return 2 ;;
  esac
  m=1; for i in 1 2 3; do
    echo "== $(date '+%F %R') $1, intento $i"
    XNVG_FONDO=1 "${orden[@]}" && { m=0; break; }
    [ $i = 3 ] || sleep "${XNVG_PAUSA:-60}"
  done
  rm -f "$P"   # done or given up: not again at the next start
  case "$1$m" in
    cuda0) ventana "CUDA ya está lista. Si aún no has reiniciado desde que instalaste el driver, reinicia." ;;
    cuda1) ventana "El driver está instalado, pero CUDA no se pudo terminar. Con internet, abre Terminal y escribe: xnvg cuda. (Detalle: $LOG)" ;;
    descarga0) ventana "El driver de NVIDIA ya está descargado. Abre otra vez el instalador de xnu-nvg para terminar." ;;
    descarga1) ventana "No se pudo descargar el driver de NVIDIA. Revisa internet y abre otra vez el instalador de xnu-nvg: sigue donde quedó. (Detalle: $LOG)" ;;
  esac
  [ "$1" != descarga ] || rm -rf "$W"
  launchctl bootout "system/$L" >/dev/null 2>&1
  return 0
}
case "${1:-}" in
  poner) poner "${2:?cuda o descarga}" "${3:-}" ;;
  quitar) quitar; exit 0 ;;
  activo) [ -f "$P" ] ;;
  trabajo) trabajo "${2:?cuda o descarga}" ;;
  *) sed -n 3,10p "$0"; exit 2 ;;
esac
