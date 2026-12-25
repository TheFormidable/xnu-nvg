#!/bin/sh
# The black layer that goes away on the next redraw (Strata, 25-dic): run it, go to the app, make it happen and keep the
# hands off. It looks at the screen every second; when much more of it turns black than at the start, it writes NVGA's
# plane state (debug.nvga_dumpsurf) and the log right then, and keeps that capture. Nothing is changed.
#   sh cazar_negro.sh        output in ~/xnu-nvg-work/negro/
set -u
O=$HOME/xnu-nvg-work/negro; mkdir -p "$O"
command -v python3 >/dev/null || { echo "falta python3"; exit 1; }
sudo -v || exit 1
sudo sysctl debug.nvga_sampleup=1 2>/dev/null   # kext with it: each upload records how empty the memory was
black() {   # per mil of the screen that is pure black
    screencapture -x -t jpg "$O/ahora.jpg" && sips -Z 320 -s format bmp "$O/ahora.jpg" --out "$O/ahora.bmp" >/dev/null 2>&1 || return 1
    python3 -c '
import struct, sys
d = open(sys.argv[1], "rb").read()
off = struct.unpack_from("<I", d, 10)[0]; w, h = struct.unpack_from("<ii", d, 18); bpp = struct.unpack_from("<H", d, 28)[0] // 8
row = (w * bpp + 3) & ~3; n = 0
for y in range(abs(h)):
    for x in range(w):
        p = off + y * row + x * bpp
        n += d[p] < 6 and d[p + 1] < 6 and d[p + 2] < 6
print(n * 1000 // (w * abs(h)))' "$O/ahora.bmp"
}
echo "Pon Strata al frente, SIN negro todavia. Empiezo en 5 s."; sleep 5
base=$(black) || { echo "no puedo capturar la pantalla (permiso de Grabacion de pantalla de Terminal)"; exit 1; }
echo "Vigilando (4 min). Provoca el negro y no toques raton ni teclado."
i=0
while [ $i -lt 200 ]; do
    now=$(black) || break
    if [ "$now" -gt $((base + 100)) ]; then
        cp "$O/ahora.jpg" "$O/negro.jpg"
        sudo -n sysctl debug.nvga_dumpsurf=1 >/dev/null || echo "sin sudo: no hay volcado"
        screencapture -x -t jpg "$O/despues.jpg"
        sleep 2
        /usr/bin/log show --last 1m --predicate 'process == "kernel" AND eventMessage CONTAINS "NVGA"' > "$O/negro.log"
        /usr/bin/log show --last 1m --info --predicate 'process == "WindowServer" AND subsystem BEGINSWITH "com.theformidable"' > "$O/ws.log"
        sudo -n sysctl debug.nvga_sampleup=0 >/dev/null 2>&1
        printf '\a'; echo "CAZADO ($base -> $now por mil). Responde: listo"; exit 0
    fi
    sudo -n -v 2>/dev/null
    i=$((i + 1)); sleep 1
done
sudo -n sysctl debug.nvga_sampleup=0 >/dev/null 2>&1
echo "No vi el negro. Vuelve a lanzarlo y repite."
