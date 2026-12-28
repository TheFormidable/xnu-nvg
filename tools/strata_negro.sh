#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Does Strata still show black layers WITHOUT the WebKit workaround? Loads the model 4 times (Strata's local API) and
# looks at the screen. Takes the GPU lock, puts both WebKit settings back as they were. Do not touch mouse or keyboard.
#   sh strata_negro.sh        captures and result in ~/xnu-nvg-work/negro/strata/
set -u
M=qwen4-35b-a3b-ad-uncensored-iq2_xxs; ID=ai.strata.desktop; K=WebKitDebugAcceleratedDrawingEnabled
O=$HOME/xnu-nvg-work/negro/strata; L=$HOME/xnu-nvg-work/.gpu-lock; mkdir -p "$O"
command -v python3 >/dev/null || { echo "falta python3"; exit 1; }
black() {   # capture $1, print its per mil of pure black
    screencapture -x -t jpg "$O/$1.jpg" && sips -Z 320 -s format bmp "$O/$1.jpg" --out "$O/x.bmp" >/dev/null 2>&1 || { echo -1; return; }
    python3 -I -c '
import struct, sys
d = open(sys.argv[1], "rb").read()
off = struct.unpack_from("<I", d, 10)[0]; w, h = struct.unpack_from("<ii", d, 18); b = struct.unpack_from("<H", d, 28)[0] // 8
row = (w * b + 3) & ~3
print(sum(max(d[off+y*row+x*b:off+y*row+x*b+3]) < 6 for y in range(abs(h)) for x in range(w)) * 1000 // (w * abs(h)))' "$O/x.bmp"
}
mkdir "$L" 2>/dev/null || { echo "la GPU esta ocupada: $(cat "$L/owner" 2>/dev/null)"; exit 1; }
echo "strata_negro.sh $(date '+%H:%M')" > "$L/owner"
G=$(defaults read -g $K 2>/dev/null); A=$(defaults read $ID $K 2>/dev/null)
quit() { osascript -e "quit app id \"$ID\"" >/dev/null 2>&1; sleep 5; pkill -x strata-desktop; sleep 2; }
put() { case "$2" in 1) defaults write $1 $K -bool true;; 0) defaults write $1 $K -bool false;; esac; }
end() { quit; put -g "$G"; put $ID "$A"; rm -rf "$L"; }
trap end EXIT; trap 'exit 1' INT TERM HUP
defaults delete -g $K 2>/dev/null; defaults delete $ID $K 2>/dev/null
echo "No toques raton ni teclado."
n=0; done_=0
for i in 1 2 3 4; do
    quit; open -b $ID || { echo "no puedo abrir Strata"; exit 1; }; sleep 8
    base=$(black antes$i); [ "$base" -ge 0 ] || { echo "no puedo capturar la pantalla"; exit 1; }
    curl -s -m20 -X POST http://127.0.0.1:47831/api/native/operations -H 'Content-Type: application/json' -H 'x-strata-client: strata-negro' \
        -d "{\"kind\":\"load\",\"args\":{\"model\":\"$M\",\"resourceProfile\":\"work\",\"vision\":\"no\"}}" >/dev/null || { echo "la API de Strata no responde"; exit 1; }
    worst=0; ok=; k=0
    while [ $k -lt 60 ]; do
        now=$(black carga$i); [ $((now - base)) -gt $worst ] && { worst=$((now - base)); cp "$O/carga$i.jpg" "$O/peor$i.jpg"; }
        curl -s -m3 -o /dev/null -w '%{http_code}' http://127.0.0.1:18500/v1/models | grep -qE '200|401' && { ok=1; break; }
        sleep 3; k=$((k + 1))
    done
    sleep 5; now=$(black carga$i); [ $((now - base)) -gt $worst ] && worst=$((now - base))
    [ -n "$ok" ] || { echo "carga $i: el modelo no termino de cargar"; continue; }
    done_=$((done_ + 1)); [ $worst -gt 50 ] && n=$((n + 1))
    echo "carga $i: negro extra $worst por mil"
done
echo "RESULTADO: negro en $n de $done_ cargas (sin rodeo)" | tee "$O/resultado.txt"
