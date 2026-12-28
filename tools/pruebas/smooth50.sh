#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Smooth Motion in a real game, the shortest check: set Minecraft to max 50 FPS with VSync off, run this, go back to the
# game and play. After 70 s it says whether NVIDIA's layer doubled the frames (about 100 presented a second) or not
# (about 50), from the log nvg_vkapps writes every 2 s. It only reads; it changes nothing. No sudo.
S=${1:-70}
echo "Vuelve a Minecraft y juega sin pausar (máximo 50 FPS, VSync apagado). Mido durante $S s."
sleep "$S"
pid=
for p in $(pgrep -x java); do
    if lsof -p "$p" 2>/dev/null | grep -q libnvg_vkapps; then pid=$p; fi
done
[ -n "$pid" ] || { echo "SMOOTH50 SIN RESULTADO: no hay un Minecraft abierto que use el Vulkan de NVIDIA."; exit 1; }
capa=no
if lsof -p "$pid" 2>/dev/null | grep -q libnvg_vkpresent; then capa=si; fi
# median of the last 40 s, so that switching back to the game does not count
n=$(log show --last 40s --style compact --predicate "processID == $pid AND eventMessage CONTAINS \"NVG_VKAPPS\"" 2>/dev/null |
    sed -n 's/.* presented \([0-9]*\)\.[0-9]*\/s.*/\1/p' | sort -n | awk '{ a[NR] = $1 } END { if (NR) print a[int((NR + 1) / 2)] }')
[ -n "$n" ] || { echo "SMOOTH50 SIN RESULTADO: capa=$capa, sin líneas NVG_VKAPPS (¿el juego estaba parado?)."; exit 1; }
d="capa=$capa, $n presentados/s"
if [ "$capa" = si ] && [ "$n" -ge 80 ] && [ "$n" -le 120 ]; then echo "SMOOTH50 PASS: genera fotogramas ($d)."
elif [ "$n" -ge 35 ] && [ "$n" -le 65 ]; then echo "SMOOTH50 FAIL: no genera fotogramas ($d)."; exit 1
else echo "SMOOTH50 SIN CONCLUSIÓN: $d. Comprueba que el máximo sea 50 FPS y repite."; exit 1; fi
