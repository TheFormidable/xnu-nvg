#!/bin/bash
# captura de logs de Angry Birds en K1 (14-dic, k1-14h): como k1-14d, más NVG_S3_DUMP_REFUSED (NVuc y claves rechazados
# en ./refused). El juego no está en sandbox: launchctl setenv antes de open le pasa la variable y unsetenv al final la quita.
# Uso: ./ab-captura.sh [segundos máx., 600 por defecto]; termina antes si se cierra el juego (juega hasta ganar para ver las estrellas).
D=$(cd "$(dirname "$0")" && pwd); cd "$D"; MAX=${1:-600}; mkdir -p refused
P='process == "AngryBirdsReloaded" OR (process == "WindowServer" AND (sender == "NVGMetal" OR sender == "libnvg_abi.dylib" OR eventMessage CONTAINS "NVGMTL" OR eventMessage CONTAINS "command buffer")) OR (process == "kernel" AND (sender == "NVGAccelerator" OR sender == "NVGFramebuffer" OR sender == "XnuNvgRM" OR sender == "NVGDisplay" OR eventMessage CONTAINS "NVRM"))'
/usr/bin/log stream --level debug --style compact --predicate "$P" > stream.txt 2>&1 & LS=$!
( while :; do echo "$(date +%T) $(ioreg -l -w0 | grep -m1 '"nvga-present" =' | grep -oE '"(flips|pipe-[a-z-]+|scan-[a-z-]+|plane-pick[a-z-]*)"=[0-9]+' | tr '\n' ' ')" >> ioreg.txt
          echo "$(date +%T) $(lsappinfo info -only name "$(lsappinfo front)")" >> front.txt; sleep 2; done ) & LP=$!
trap 'launchctl unsetenv NVG_S3_DUMP_REFUSED; kill $LP $LS 2>/dev/null' EXIT
launchctl setenv NVG_S3_DUMP_REFUSED "$D/refused"
sleep 3; echo "$(date +%T) open (NVG_S3_DUMP_REFUSED=$(launchctl getenv NVG_S3_DUMP_REFUSED))" > juego.txt
open -a /Applications/AngryBirdsReloaded.app; sleep 5
PID=$(pgrep -x AngryBirdsReloaded); echo "$(date +%T) pid $PID; env del proceso: $(ps eww -o command= -p "$PID" 2>/dev/null | grep -o 'NVG_S3_DUMP_REFUSED=[^ ]*' || echo 'no visible')" >> juego.txt
T=0; while [ $T -lt "$MAX" ] && pgrep -x AngryBirdsReloaded >/dev/null; do sleep 5; T=$((T+5)); done
if pgrep -x AngryBirdsReloaded >/dev/null; then echo "$(date +%T) quit (tiempo máx. $MAX s)" >> juego.txt; osascript -e 'quit app "AngryBirdsReloaded"'; sleep 5
  pgrep -x AngryBirdsReloaded >/dev/null && { echo "$(date +%T) pkill" >> juego.txt; pkill -x AngryBirdsReloaded; }
else echo "$(date +%T) el juego se cerró a los ${T} s" >> juego.txt; fi
sleep 10; echo "$(date +%T) fin; WindowServer $(pgrep -x WindowServer); rechazados: $(ls refused | wc -l | tr -d ' ')" >> juego.txt
