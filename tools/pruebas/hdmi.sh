#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# tools/pruebas/hdmi.sh: desenchufar y enchufar el HDMI con Isaac delante, y decir PASS/FAIL. Solo lee: no toca modos,
# GPU, kexts ni WindowServer; no toma el cerrojo. Sin sudo, unos 2 min.
# Comprueba, desde que arranca: desconexión y reconexión en NVGFB, EDID publicado válido (NVGFBEDIDValid y suma de
# cada bloque), nº de modos y 1920x1080 entre ellos, modo activo 1920x1080, la imagen (captura de pantalla con
# píxeles que no son todos negros) y Xid del núcleo. La sonda de NVGFB («probe after draw») se guarda como dato:
# lee el búfer recién asignado y da 0 también en un arranque bueno.
# Uso: tools/pruebas/hdmi.sh   (o "tools/pruebas/hdmi.sh ya" para comprobar sin desenchufar)
. "$(dirname "$0")/comun.sh"
carpeta hdmi
lim() { perl -e 'alarm shift; exec @ARGV' "$@"; }
xid() { /usr/bin/log show --last boot --predicate 'process == "kernel" AND eventMessage CONTAINS "Xid"' 2>/dev/null | grep -c "NVRM.*Xid"; }
X0=$(xid); T0=$(date '+%Y-%m-%d %H:%M:%S'); echo "ini $T0 xid $X0" > "$O/marcas.txt"
MO="$O/modos"; lim 60 clang -O1 -o "$MO" "$R/tools/pruebas/modos.c" -framework ApplicationServices 2>"$O/clang.txt" || MO=
if [ "${1:-}" != ya ]; then
  echo; echo "Ahora: desenchufa el HDMI, espera 10 s y enchúfalo firme, de una vez."
  echo "Cuando vuelva la imagen pulsa Enter (si no vuelve, espera: sigue solo a los 3 min)."
  read -r -t 180 _ || true
  echo "Esperando 10 s a que se asiente..."; sleep 10
fi
T1=$(date '+%Y-%m-%d %H:%M:%S'); echo "fin $T1" >> "$O/marcas.txt"
lim 120 /usr/bin/log show --style compact --start "$T0" --end "$T1" --predicate 'process == "kernel" AND eventMessage CONTAINS "NVGFB:" AND NOT eventMessage CONTAINS "flip_ext #"' 2>/dev/null \
  | grep -v '^Timestamp' > "$O/nvgfb.log"
ioreg -r -c NVGFramebuffer -l -d1 2>/dev/null | grep -E '"NVGFBEDID(Valid)?"' > "$O/edid-ioreg.txt"
[ -n "$MO" ] && lim 20 "$MO" > "$O/modos.txt" 2>&1
lim 20 screencapture -x -t bmp "$O/captura.bmp" 2>/dev/null
X1=$(xid)
F=0; ok() { echo "  ok   $*"; }; ko() { echo "  FAIL $*"; F=1; }; na() { echo "  --   $*"; }
echo; echo "== HDMI ($O) =="
if [ "${1:-}" != ya ]; then
  grep -qE 'gone|connected 0' "$O/nvgfb.log" && ok "desconexión vista" || ko "no vi la desconexión"
  grep -qE 'HDMI connected 1 changes' "$O/nvgfb.log" && ok "reconexión: $(grep -E 'HDMI connected 1 changes' "$O/nvgfb.log" | tail -1 | sed 's/.*changes/changes/')" || ko "no vi la reconexión"
fi
n=$(grep -c 'EDID malformed' "$O/nvgfb.log"); [ "$n" = 0 ] && ok "sin «EDID malformed»" || na "«EDID malformed» $n veces (relecturas)"
grep -q '"NVGFBEDIDValid" = Yes' "$O/edid-ioreg.txt" && ok "NVGFBEDIDValid = Yes" || ko "NVGFBEDIDValid no es Yes: $(cut -c1-60 "$O/edid-ioreg.txt" | tr '\n' ' ')"
s=$(sed -n 's/.*"NVGFBEDID" = <\([0-9a-f]*\)>.*/\1/p' "$O/edid-ioreg.txt" | python3 -I -c '
import sys; h = sys.stdin.read().strip(); b = bytes.fromhex(h) if h else b""
blk = [sum(b[i:i+128]) % 256 for i in range(0, len(b), 128)]
print(len(b), "B", "ok" if b[:8] == bytes.fromhex("00ffffffffffff00") and len(b) % 128 == 0 and len(b) // 128 == b[126] + 1 and not any(blk) else "mal", "sumas", blk)' 2>&1)
case "$s" in *" ok "*) ok "EDID $s";; *) ko "EDID $s";; esac
if [ -s "$O/modos.txt" ]; then
  nm=$(grep -c '^mode' "$O/modos.txt"); cur=$(sed -n 's/^current //p' "$O/modos.txt")
  [ "$nm" -ge 6 ] && ok "$nm modos" || ko "solo $nm modos (de reserva)"
  grep -q '^mode 1920x1080' "$O/modos.txt" && ok "1920x1080 en la lista" || ko "1920x1080 no está en la lista"
  case "$cur" in 1920x1080*) ok "modo activo $cur";; *) ko "modo activo $cur";; esac
else ko "no pude leer los modos ($(head -1 "$O/clang.txt"))"; fi
grep 'lit:' "$O/nvgfb.log" | tail -1 | sed 's/.*lit:/  dato lit:/'
grep 'probe ' "$O/nvgfb.log" | tail -1 | sed 's/.*probe /  dato probe /' | cut -c1-200
if [ -s "$O/captura.bmp" ]; then
  p=$(python3 -I -c '
import sys, struct; d = open(sys.argv[1], "rb").read()
off = struct.unpack_from("<I", d, 10)[0]; w, h = struct.unpack_from("<ii", d, 18); bp = struct.unpack_from("<H", d, 28)[0] // 8
row = (w * bp + 3) & ~3; h = abs(h); n = nz = 0
for y in range(0, h, max(1, h // 40)):
    for x in range(0, w, max(1, w // 40)):
        i = off + y * row + x * bp; n += 1; nz += any(d[i:i+3])
print(w, h, nz, n)' "$O/captura.bmp" 2>&1)
  set -- $p; [ "${3:-0}" -gt 0 ] 2>/dev/null && ok "captura ${1}x${2}: $3 de $4 puntos con color" || ko "captura negra o ilegible: $p"
else na "sin captura (¿permiso de grabación de pantalla para Terminal?)"; fi
[ "$X1" = "$X0" ] && ok "Xid sin cambios ($X0)" || ko "Xid nuevo: $X0 -> $X1"
rm -f "$O/captura.bmp" "$MO"
[ $F = 0 ] && echo "HDMI PASS" || echo "HDMI FAIL"
echo "¿Volvió la imagen a 1920x1080 nítida? Escríbelo en el hilo. Guardado en $O"
