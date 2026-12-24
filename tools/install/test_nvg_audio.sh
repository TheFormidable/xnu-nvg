#!/bin/bash
# Prueba de host de nvg-audio.sh con sysctl y stat simulados.
X=$(cd "$(dirname "$0")" && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
F=0; ok() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; F=1; fi; }
mkdir "$T/bin"
cat > "$T/bin/sysctl" <<'S'
#!/bin/bash
case "$*" in
  "-n kern.bootargs") cat "$T/bootargs";;
  "-n debug.nmhda_on") [ -f "$T/step" ] && cat "$T/step";;
  debug.nmhda_on=*) n=${1#*=}; [ "$n" = "$(cat "$T/refuse" 2>/dev/null)" ] && exit 1
     [ "$n" = "$(cat "$T/hang" 2>/dev/null)" ] && { kill -9 $PPID; exit 1; }
     echo "$n" > "$T/step"; echo "$n" >> "$T/writes";;
esac
S
printf '#!/bin/bash\ncat "$T/console"\n' > "$T/bin/stat"
printf '#!/bin/bash\n:\n' > "$T/bin/sync"
chmod +x "$T/bin/"*
export T NVGA_DIR="$T/dir" NVGA_PLIST="$T/job.plist" NVGA_POLL=0 NVGA_SETTLE=0 NVGA_FLUSH=0 NVGA_STEP=0 NVGA_TRIES=2
sed "s|^PATH=.*|PATH=$T/bin:/usr/bin:/bin|" "$X/nvg-audio.sh" > "$T/a.sh"
reset() { rm -rf "$T/dir" "$T/writes" "$T/refuse" "$T/hang"; echo 0 > "$T/step"; echo isaac > "$T/console"; echo "-v" > "$T/bootargs"; }
run() { bash "$T/a.sh" >"$T/out" 2>&1; }
writes() { [ -f "$T/writes" ] && tr "\n" " " < "$T/writes"; }
reset; run; ok "cuatro pasos y sin marca" '[ "$(writes)" = "1 2 3 4 " ] && [ ! -e "$T/dir/pendiente" ]'
run; ok "ya encendido: nada" '[ "$(writes)" = "1 2 3 4 " ]'
reset; echo "-v nvgaudio=0" > "$T/bootargs"; run; ok "nvgaudio=0" '[ -z "$(writes)" ]'
reset; rm "$T/step"; run; ok "sin NMHDA" '[ -z "$(writes)" ]'
reset; echo root > "$T/console"; run; ok "sin sesión" '[ -z "$(writes)" ]'
reset; echo 3 > "$T/hang"; run; ok "cuelgue en el paso 3 deja la marca" '[ "$(writes)" = "1 2 " ] && grep -q "paso 3" "$T/dir/pendiente"'
rm "$T/hang"; echo 0 > "$T/step"; run; ok "tras el cuelgue no reintenta" '[ "$(writes)" = "1 2 " ]'
reset; echo 2 > "$T/refuse"; run; ok "rechazo del driver: para, sin marca" '[ "$(writes)" = "1 " ] && [ ! -e "$T/dir/pendiente" ]'
reset; bash "$T/a.sh" install >/dev/null; ok "install" '[ -f "$T/dir/nvg-audio.sh" ] && grep -q "$T/dir/nvg-audio.sh" "$T/job.plist"'
bash "$T/a.sh" remove >/dev/null; ok "remove" '[ ! -e "$T/dir" ] && [ ! -e "$T/job.plist" ]'
exit $F
