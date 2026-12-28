#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# tools/comprobar_reposo.sh: read-only check after sleeping the Mac by hand (Apple menu > Sleep, wait 30 s, wake).
# It never puts the Mac to sleep. Result also in ~/xnu-nvg-work/reposo-dormir.txt. Runs from stdin too.
set -u
W=$HOME/xnu-nvg-work; mkdir -p "$W"; OUT=$W/reposo-dormir.txt
secs() { sysctl -n "$1" | sed 's/^{ sec = \([0-9]*\).*/\1/'; }
check() {
  local slept woke boot log bad=0 f=org.nvmetrics.nvg.fan
  boot=$(secs kern.boottime); slept=$(secs kern.sleeptime); woke=$(secs kern.waketime)
  if [ "$slept" -lt "$boot" ] || [ "$woke" -lt "$slept" ]; then
    echo "Este arranque no ha dormido: menú Apple > Reposo, espera 30 s, despiértalo y repite."; return 2
  fi
  echo "macOS $(sw_vers -productVersion): durmió $((woke - slept)) s"
  log=$(/usr/bin/log show --style compact --start "$(date -r $((slept - 60)) '+%Y-%m-%d %H:%M:%S')" \
        --predicate 'process == "kernel"' 2>/dev/null \
        | grep -E 'NVRM: (sleep|wake):|NVRM: Xid|GPU LOST|channel taken for hung|channel error|NVGFramebuffer.*wake')
  echo "$log" | tail -12
  echo "$log" | grep -q 'rm_power_management(STANDBY) 0x0' || { echo "FALLA: la GPU no guardó al dormir"; bad=1; }
  echo "$log" | grep -q 'rm_power_management(RESUME) 0x0, user channels restarted 0x0' \
    || { echo "FALLA: la GPU no se recuperó al despertar"; bad=1; }
  if echo "$log" | grep -qE 'NVRM: Xid|GPU LOST|channel taken for hung|channel error|does not answer'; then
    echo "FALLA: errores de GPU tras dormir"; bad=1
  fi
  echo "--- audio"
  if system_profiler SPAudioDataType 2>/dev/null | grep -qE 'HDMI|DisplayPort'; then
    afplay /System/Library/Sounds/Glass.aiff 2>/dev/null
    echo "salida HDMI presente (acaba de sonar una campana)"
  else
    echo "FALLA: no está la salida de audio HDMI"; bad=1
  fi
  echo "--- ventiladores"
  if [ ! -f /Library/LaunchDaemons/$f.plist ]; then echo "ayudante no instalado"
  elif launchctl print system/$f 2>/dev/null | grep -q 'state = running'; then
    echo "ayudante en marcha"; tail -3 /Library/Logs/$f.log 2>/dev/null
  else echo "FALLA: el ayudante de ventiladores no está en marcha"; tail -5 /Library/Logs/$f.log 2>/dev/null; bad=1; fi
  echo
  [ "$bad" = 0 ] && echo "RESULTADO: OK" || echo "RESULTADO: hay fallos"
  echo "A ojo: ¿volvió la imagen?, ¿sonó la campana?, ¿HDR sigue igual en Ajustes > Pantallas?"
  return $bad
}
check 2>&1 | tee "$OUT"
exit "${PIPESTATUS[0]}"
