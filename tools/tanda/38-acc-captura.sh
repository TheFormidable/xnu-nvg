#!/bin/bash
# tools/tanda/38-acc-captura.sh OUT: AUDITORIA-REFERENCIA A4 (screen capture measured) and the baseline for A1 (page-off
# without the family's lock) and A5 (Xid 69 of Control Center / SecurityAgent). Records 5 s of the screen with
# screencapture (the system's ScreenCaptureKit path: WindowServer's planes read back by the CPU, i.e. page-offs), then
# reads NVGA's page-off counters and the Xid of the boot. Needs Screen Recording for the app that runs it (Terminal).
# Checks: (1) the capture produced a file; (2) no page-off failed during it, with its count and longest copy (A1 baseline:
# with the lock held, WindowServer waits that long); (3) no Xid 69 this boot (A5; open Control Center once before).
# No sudo, < 1 min.
set -u
O=${1:?carpeta de resultados}; mkdir -p "$O" || exit 2
# screencapture ignores SIGALRM while it waits for the Screen Recording permission (reinicio13: 13 min stuck), so the
# limit ends the command with TERM and then KILL from a watchdog
lim() { t=$1; shift; "$@" & p=$!; ( sleep "$t"; kill -TERM "$p" 2>/dev/null; sleep 2; kill -KILL "$p" 2>/dev/null ) & w=$!
        wait "$p"; r=$?; kill "$w" 2>/dev/null; return $r; }
cs() { ioreg -r -c NVGAccelerator -d 1 2>/dev/null | grep -o '"nvga-copy-stats" = {[^}]*}' | head -1; }
num() { v=$(printf '%s\n' "$1" | sed -n "s/.*\"$2\"=\([0-9]*\).*/\1/p" | head -1); echo "${v:-0}"; }
b=$(cs); t0=$(date '+%Y-%m-%d %H:%M:%S')
rm -f "$O/captura.mov"
lim 30 screencapture -v -V 5 -x "$O/captura.mov" >/dev/null 2>&1
a=$(cs)
printf 'antes: %s\ndespués: %s\n' "$b" "$a" > "$O/copy-stats.txt"
sz=$(stat -f %z "$O/captura.mov" 2>/dev/null || echo 0)
if [ "${sz:-0}" -gt 100000 ]; then echo "CHECK PASS ACC Captura de pantalla (A4) — 5 s grabados, $sz bytes (captura.mov)"
else echo "CHECK FAIL ACC Captura de pantalla (A4) — sin vídeo (${sz:-0} bytes): ¿permiso de Grabación de pantalla para Terminal?"; fi
n=$(( $(num "$a" page-off-calls) - $(num "$b" page-off-calls) )); f=$(( $(num "$a" page-off-failed) - $(num "$b" page-off-failed) ))
mx=$(num "$a" page-off-max-ms)
d="$n page-offs durante la captura, $f fallidos, copia más larga del arranque ${mx:-?} ms (A1: con el cerrojo de la familia tomado, WindowServer espera eso)"
if [ "$f" = 0 ]; then echo "CHECK PASS ACC Page-off en captura (A1) — $d"; else echo "CHECK FAIL ACC Page-off en captura (A1) — $d"; fi
lim 90 /usr/bin/log show --last boot --style compact --predicate 'eventMessage CONTAINS "NVRM: Xid" AND process != "log"' 2>/dev/null > "$O/xid.txt"
x69=$(grep -cE 'Xid[^,]*, *69' "$O/xid.txt"); xa=$(grep -c 'Xid' "$O/xid.txt")
if [ "$x69" = 0 ]; then echo "CHECK PASS RMP Xid 69 (A5, Control Center / SecurityAgent) — 0 este arranque ($xa Xid en total, xid.txt)"
else echo "CHECK FAIL RMP Xid 69 (A5) — $x69 este arranque: $(grep -m1 -E 'Xid[^,]*, *69' "$O/xid.txt" | cut -c1-200)"; fi
