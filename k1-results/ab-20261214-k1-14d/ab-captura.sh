#!/bin/bash
# captura de logs de Angry Birds en K1 (14-dic): stream de log, ioreg NVGA y app delante cada 2 s; juego 60 s
D=$(cd "$(dirname "$0")" && pwd); cd "$D"
P='process == "AngryBirdsReloaded" OR (process == "WindowServer" AND (sender == "NVGMetal" OR sender == "libnvg_abi.dylib" OR eventMessage CONTAINS "NVGMTL" OR eventMessage CONTAINS "command buffer")) OR (process == "kernel" AND (sender == "NVGAccelerator" OR sender == "NVGFramebuffer" OR sender == "XnuNvgRM" OR sender == "NVGDisplay" OR eventMessage CONTAINS "NVRM"))'
/usr/bin/log stream --level debug --style compact --predicate "$P" > stream.txt 2>&1 & LS=$!
( while :; do echo "$(date +%T) $(ioreg -l -w0 | grep -m1 '"nvga-present" =' | grep -oE '"(flips|pipe-[a-z-]+|scan-[a-z-]+|plane-pick[a-z-]*)"=[0-9]+' | tr '\n' ' ')" >> ioreg.txt
          echo "$(date +%T) $(lsappinfo info -only name "$(lsappinfo front)")" >> front.txt; sleep 2; done ) & LP=$!
sleep 3; echo "$(date +%T) open" > juego.txt
open -a /Applications/AngryBirdsReloaded.app; sleep 20; screencapture -x shot20.png; echo "$(date +%T) shot" >> juego.txt; sleep 40
if pgrep -x AngryBirdsReloaded >/dev/null; then echo "$(date +%T) quit" >> juego.txt; osascript -e 'quit app "AngryBirdsReloaded"'; sleep 5
  pgrep -x AngryBirdsReloaded >/dev/null && { echo "$(date +%T) pkill" >> juego.txt; pkill -x AngryBirdsReloaded; }
else echo "$(date +%T) ya no estaba vivo" >> juego.txt; fi
sleep 10; kill $LP $LS 2>/dev/null; echo "$(date +%T) fin; WindowServer $(pgrep -x WindowServer)" >> juego.txt
