#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# tools/prueba/curioso.sh [--cuda] [--sin-apps] [--solo-fallos] [OUT]: what a new, curious user does with each thing we
# offer, demanding but short (about 15 min). The system as it booted, the quick test, every feature once (Metal 4, the
# macOS 26 fixes, and with --cuda NVENC, NVDEC, Optical Flow and OpenCL), apps killed half way, several at once, opened
# again and again, the card full, the screen modes, HDR, the .pkg and the way back, then a few apps. It only asks what
# nobody has confirmed yet (s = bien, n = mal, no answer = not verified). --solo-fallos: only what failed the run before.
set -u
. "$(dirname "$0")/comun.sh"
APPS=1; SOLO=0; O=
while [ $# -gt 0 ]; do
  case $1 in
    --cuda) export NVG_DURA_CUDA=1 ;;
    --sin-apps) APPS=0 ;;
    --solo-fallos) SOLO=1 ;;
    -*) sed -n '3,8p' "$0"; exit 2 ;;
    *) O=$1 ;;
  esac; shift
done
CARGAS=${NVG_CARGAS_DIR:-$PRUEBA/cargas}; XNVG=${NVG_XNVG:-$X/tools/xnvg}
REPOSO=${NVG_CURIOSO_REPOSO:-5}; VECES=${NVG_CURIOSO_VECES:-15}; ESPERA=${NVG_CURIOSO_APP:-8}
hay_driver || { echo "XnuNvgRM no está cargado: nada que probar (¿arrancaste desde la USB con F12?)"; exit 1; }
O=${O:-$BASE/curioso-$(date +%Y%m%d-%H%M%S)}; mkdir -p "$O" "$BASE" || exit 2; O=$(cd "$O" && pwd)
if [ $SOLO = 1 ]; then
  cp "$BASE/ultima/checks.txt" "$O/anterior.txt" 2>/dev/null || { echo "no hay una pasada anterior en $BASE/ultima"; exit 2; }
  grep -qE '^CHECK (FAIL|SKIP USO .* — no verificado)' "$O/anterior.txt" || ! grep -qE '^CHECK [A-Z]+ USO estabilidad ' "$O/anterior.txt" || { echo "nada falló en la pasada anterior: no hay nada que repetir"; exit 0; }
fi
cerrojo || exit 3
trap 'soltar' EXIT
trap 'echo interrumpida; exit 130' INT TERM HUP
rm -f "$BASE/ultima"; ln -s "$O" "$BASE/ultima"
binarios || exit 2
caffeinate -dims -w $$ >/dev/null 2>&1 &
: > "$O/checks.txt"
di() { echo "$*" | tee -a "$O/curioso.txt"; }
chk() { echo "CHECK $1 USO $2 — $3" | tee -a "$O/checks.txt" "$O/curioso.txt"; }
paso() { di "== $1 $(date +%H:%M:%S)"; sync; }
# toca NAME: with --solo-fallos, only the sections that failed the time before
# after a run that never ended (no stability line), also what it did not reach
toca() {
  [ $SOLO = 1 ] || return 0
  grep -qE "^CHECK (FAIL [A-Z]+ $1 |SKIP USO $1 — no verificado)" "$O/anterior.txt" && return 0
  ! grep -qE '^CHECK [A-Z]+ USO estabilidad ' "$O/anterior.txt" && ! grep -qE "^CHECK [A-Z]+ [A-Z]+ $1 " "$O/anterior.txt"
}
fichero() { local f; for f in "$CARGAS"/[0-9]*-"$1".sh; do [ -x "$f" ] && { echo "$f"; return 0; }; done; return 1; }
vuelta() {   # NAME SECONDS OUTPUT: one round of a load
  local d=$O/cargas/$1; mkdir -p "$d"; ronda "$2" "$(fichero "$1")" "$d" > "$3" 2>&1; }
dialogo() {   # QUESTION: a window on top (the app being asked about hides the Terminal). 1 = no window could be shown
  [ "${NVG_CURIOSO_DIALOGO:-1}" = 1 ] && command -v osascript >/dev/null 2>&1 || return 1
  osascript -e 'on run a' -e 'activate' \
    -e 'set r to display dialog (item 1 of a) with title "Prueba xnu-nvg" buttons {"No", "No lo sé", "Sí"} giving up after '"${NVG_CURIOSO_RESPUESTA:-180}" \
    -e 'if gave up of r then return "sin respuesta"' -e 'return button returned of r' -e 'end run' "$1" 2>/dev/null
}
tecleado() {   # QUESTION: typed in the Terminal; what was typed before the question does not count
  local r= i=0
  [ ! -t 0 ] || while read -r -t 1 _; do :; done
  while [ $i -lt 2 ]; do
    printf '%s [s = sí, n = no, Enter = no lo sé] ' "$1" >&2
    read -r -t "${NVG_CURIOSO_RESPUESTA:-180}" r || { r=; echo >&2; break; }
    echo >&2
    case $r in ''|[sSyYnN]*) break ;; esac
    i=$((i + 1))
  done
  echo "${r:-sin respuesta}"
}
respuesta() { dialogo "$1" || tecleado "$1"; }
pregunta() {   # NAME QUESTION
  local r; r=$(respuesta "$2")
  case $r in [sSyY]*) [ "$r" != "sin respuesta" ] && { chk PASS "$1" "visto por el usuario"; return; }; chk SKIP "$1" "no verificado (sin respuesta)" ;;
    No|[nN]|[nN][oO]) chk FAIL "$1" "el usuario dice que no: $2" ;;
    *) chk SKIP "$1" "no verificado (respuesta: $r)" ;; esac
}
# CUDA uses the loaded NVGRM only with the user's yes for this boot (/Users/Shared/xnu-nvg/cuda-gpu-ok)
if [ "${NVG_DURA_CUDA:-0}" = 1 ]; then
  OK=${NVG_CUDA_OK:-/Users/Shared/xnu-nvg/cuda-gpu-ok}
  u=$(kextstat -l 2>/dev/null | sed -n 's/.*com\.theformidable\.xnu-nvg\.NVGRM ([^)]*) \([0-9A-F-]*\).*/\1/p' | head -1)
  if [ -n "$u" ] && [ "$(cat "$OK" 2>/dev/null)" != "$u" ]; then
    r=$(respuesta "¿Permites las pruebas de CUDA en este arranque?")
    case $r in sin\ respuesta) ;; [sSyY]*) mkdir -p "$(dirname "$OK")" && echo "$u" > "$OK" ;; esac
  fi
fi
x0=$(xid); w0=$(ws_pid); v0=$(vram_mb); r0=$(ws_mb); MOTIVO=
# after each step: a new Xid or a WindowServer restart ends every use of the GPU
sano() {
  local x w; x=$(xid); w=$(ws_pid)
  if ! hay_driver; then MOTIVO="el driver ha desaparecido tras $1"
  elif [ "${x:-0}" -gt "${x0:-0}" ]; then MOTIVO="Xid nuevo (${x0:-0} -> $x) tras $1"
  elif [ "$w" != "$w0" ]; then MOTIVO="WindowServer se reinició tras $1"
  else return 0; fi
  di "PARO: $MOTIVO"; return 1
}
di "Prueba del usuario curioso: unos 15 min. Guarda tu trabajo: llena la memoria de vídeo y cierra apps a la fuerza, y el Mac podría colgarse."
s=${NVG_CURIOSO_AVISO:-10}; [ "$s" = 0 ] || { echo "Empieza en $s s (Ctrl+C para cancelar)."; sleep "$s"; }

prog() {   # NAME: the built program, or built now into the results folder
  local m=$NVG_PRUEBA_BIN/$1
  [ -x "$m" ] || { m=$O/$1; bash "$PRUEBA/compilar.sh" --uno "$1" "$m" > "$O/$1-compilar.txt" 2>&1; }
  [ -x "$m" ] && echo "$m"
}
registro() {   # PREDICATE log-show-arguments...: the driver's lines of the system log, without log's own header
  local q=$1; shift
  perl -e 'alarm 150; exec @ARGV' log show --style compact --info --predicate "$q" "$@" 2>/dev/null | grep -v -e '^Filtering' -e 'log run'
}
T0=$(date '+%Y-%m-%d %H:%M:%S')

# 0. the system as it booted: macOS 26 loads and runs our pieces without complaining
if toca sistema; then
  paso "el sistema como arrancó"
  registro 'eventMessage CONTAINS "NVGA" OR eventMessage CONTAINS "NVGMetal" OR eventMessage CONTAINS "air2nvvm" OR eventMessage CONTAINS "present stall"' --last boot > "$O/registro.txt"
  mal=
  while IFS='~' read -r re que; do
    k=$(grep -cE "$re" "$O/registro.txt"); [ "$k" = 0 ] || mal="$mal $k $que;"
  done <<'ERR'
NVGA: no se adjunta~veces el acelerador no se adjuntó
pipeline state creation failed~pipelines sin crear
no AIR entry~shaders sin entrada AIR
tiled backing: (alias refused|the other)~texturas rechazadas
present stall~atascos de pantalla
ERR
  if [ -n "$mal" ]; then chk FAIL sistema "en el registro desde el arranque:$mal (registro.txt)"
  else chk PASS sistema "macOS $(sw_vers -productVersion) ($(sw_vers -buildVersion)), sin errores del driver en el registro"; fi
fi

# 1. every offered thing, the quick way
# the files of the quick test that printed a failure the time before (all of them if it was something else)
partes() {
  local c p=
  for c in $(sed -n 's/^CHECK FAIL \([A-Z]*\) .*/\1/p' "$O/anterior.txt" | grep -vE '^(USO|DURA)$' | sort -u); do
    case $c in RMP) p="$p 10" ;; FBR) p="$p 20" ;; ACC) p="$p 30" ;; AIR) p="$p 40" ;; MTL) p="$p 45 46 47 48 49 50 63 80" ;;
      VID) p="$p 50" ;; GL) p="$p 60" ;; VK) p="$p 62" ;; *) echo todo; return ;; esac
  done
  echo $p
}
p=; [ $SOLO = 0 ] || p=$(partes)
if [ $SOLO = 0 ] || [ -n "$p" ]; then
  paso "lo básico (prueba corta)"
  [ "$p" = todo ] && p=
  NVG_CORTA_PARTES=$p bash "$PRUEBA/corta.sh" "$O/basico" > "$O/basico.txt" 2>&1; rc=$?
  grep '^CHECK ' "$O/basico.txt" | awk '!x[$0]++' >> "$O/checks.txt"; grep -E '^(CHECK FAIL|RESULTADO)' "$O/basico.txt" | tee -a "$O/curioso.txt"
  [ $rc = 0 ] || grep -q '^CHECK FAIL' "$O/basico.txt" || chk FAIL basico "corta.sh salió con $rc sin decir qué (basico.txt)"
  sano "la prueba corta"
fi

# 2. each feature, once and hard
for c in "$CARGAS"/[0-9]*.sh; do
  [ -x "$c" ] && [ -z "$MOTIVO" ] || continue
  n=$(basename "$c" .sh); n=${n#*-}; toca "carga-$n" || continue
  paso "$n"; vuelta "$n" "$(limite "$c")" "$O/$n.txt"; rc=$?
  case $rc in
    0) chk PASS "carga-$n" "una vuelta exigida" ;;
    2) chk SKIP "carga-$n" "$(tail -1 "$O/$n.txt" | cut -c1-200)" ;;
    142) chk FAIL "carga-$n" "colgada (más de $(limite "$c") s)" ;;
    *) chk FAIL "carga-$n" "rc $rc: $(motivo_de "$O/$n.txt")" ;;
  esac
  sano "$n"
done

# 3. apps closed by force half way, as a user does with a stuck game; the card must come back and keep working
if [ -z "$MOTIVO" ] && toca cierre-forzado; then
  paso "cerrar apps a la fuerza"; a=$(vram_mb); n_c=0; medio=0; mal=; sigue=
  for n in vram videotoolbox video-vulkan opengl metal-render; do
    fichero "$n" >/dev/null || continue
    s=3; [ "$n" != vram ] || s=8
    vuelta "$n" "${NVG_CURIOSO_CORTE:-$s}" "$O/cierre-$n.txt"; rc=$?
    case $rc in 142) n_c=$((n_c + 1)); medio=$((medio + 1)) ;; 0) n_c=$((n_c + 1)) ;; 2) continue ;;
      *) mal="$mal $n falló antes de cerrarla: $(motivo_de "$O/cierre-$n.txt");" ;; esac
    [ "$n" = vram ] || sigue=${sigue:-$n}
    sano "cerrar $n a la fuerza" || break
  done
  sleep "$REPOSO"; b=$(vram_mb)
  [ $((b - a)) -le 1024 ] || mal="$mal no devuelve la memoria de vídeo: $a -> $b MB;"
  if [ -z "$MOTIVO" ] && [ -n "$sigue" ]; then
    vuelta "$sigue" "$(limite "$(fichero "$sigue")")" "$O/despues.txt" || mal="$mal después, $sigue ya no funciona: $(motivo_de "$O/despues.txt");"
    sano "usar $sigue después"
  fi
  if [ -n "$mal$MOTIVO" ]; then chk FAIL cierre-forzado "${mal# } $MOTIVO"
  elif [ $n_c = 0 ]; then chk SKIP cierre-forzado "no hay nada que cerrar"
  else chk PASS cierre-forzado "$n_c apps cerradas ($medio a medio trabajo), memoria devuelta y sigue funcionando"; fi
fi

# 4. several things at once
if [ -z "$MOTIVO" ] && toca varias-a-la-vez; then
  paso "varias cosas a la vez"; P=(); N=(); mal=; n_c=0
  for n in video-vulkan videotoolbox vulkan opengl metal-presentacion metal-compute; do
    f=$(fichero "$n") || continue
    vuelta "$n" "$(limite "$f")" "$O/junta-$n.txt" & P+=($!); N+=("$n")
  done
  i=0; for p in ${P[@]+"${P[@]}"}; do
    wait "$p"; rc=$?; n=${N[$i]}; i=$((i + 1))
    case $rc in 0) n_c=$((n_c + 1)) ;; 2) ;; *) mal="$mal $n (rc $rc): $(motivo_de "$O/junta-$n.txt");" ;; esac
  done
  sano "varias cosas a la vez"
  if [ -n "$mal$MOTIVO" ]; then chk FAIL varias-a-la-vez "${mal# } $MOTIVO"
  elif [ $n_c = 0 ]; then chk SKIP varias-a-la-vez "no hay qué lanzar"
  else chk PASS varias-a-la-vez "$n_c a la vez, todas bien"; fi
fi

# 5. open and close, again and again
if [ -z "$MOTIVO" ] && toca abrir-y-cerrar; then
  paso "abrir y cerrar $VECES veces"; a=$(vram_mb); wa=$(ws_mb); mal=; n_c=0; i=0
  while [ $i -lt "$VECES" ] && [ -z "$mal" ]; do
    for n in metal-render vulkan; do
      f=$(fichero "$n") || continue
      vuelta "$n" "$(limite "$f")" "$O/repetir.txt"; rc=$?
      case $rc in 0) n_c=$((n_c + 1)) ;; 2) ;; *) mal="$n falló en la vez $((i + 1)) (rc $rc): $(motivo_de "$O/repetir.txt");" ;; esac
    done
    i=$((i + 1)); sano "abrir y cerrar" || break
  done
  sleep "$REPOSO"; b=$(vram_mb); wb=$(ws_mb)
  [ $((b - a)) -le 1024 ] && [ $((wb - wa)) -le 1024 ] || mal="$mal acumula memoria: VRAM $a -> $b MB, WindowServer $wa -> $wb MB"
  if [ -n "$mal$MOTIVO" ]; then chk FAIL abrir-y-cerrar "$mal $MOTIVO"
  elif [ $n_c = 0 ]; then chk SKIP abrir-y-cerrar "no hay qué lanzar"
  else chk PASS abrir-y-cerrar "$n_c aperturas, VRAM $a -> $b MB, WindowServer $wa -> $wb MB"; fi
fi

# 6. a game that fills the card
if [ -z "$MOTIVO" ] && toca vram-llena; then
  paso "memoria de vídeo llena"
  NVG_LLENA_ESPERA=${NVG_LLENA_ESPERA:-8} bash "$PRUEBA/llena.sh" --rapida --segundos "${NVG_CURIOSO_LLENA:-30}" "$O/llena" > "$O/llena.txt" 2>&1; rc=$?
  grep '^CHECK ' "$O/llena.txt" | tee -a "$O/checks.txt" "$O/curioso.txt"
  [ $rc != 4 ] || MOTIVO="la GPU falló con la memoria llena"
  [ -n "$MOTIVO" ] || sano "llenar la memoria"
fi

# 7. changing the refresh rate and the resolution
if [ -z "$MOTIVO" ] && toca pantalla-modos; then
  paso "frecuencias y 720p (la pantalla parpadea)"
  if m=$(prog modos); then
    ronda 90 "$m" probar > "$O/modos.txt" 2>&1; rc=$?; r=$(tail -1 "$O/modos.txt")
    case $rc in 0) chk PASS pantalla-modos "${r#PASS }" ;; 2) chk SKIP pantalla-modos "${r#SKIP }" ;; *) chk FAIL pantalla-modos "rc $rc: ${r#FAIL }" ;; esac
    sano "cambiar de modo"
  else chk SKIP pantalla-modos "no se pudo preparar el programa (modos-compilar.txt)"; fi
fi

# HDR: macOS offers it when the package turns it on (nvgfbhdr); reading only, nothing is switched
if [ -z "$MOTIVO" ] && toca hdr; then
  paso "HDR"
  if m=$(prog hdr); then
    ronda 30 "$m" ver > "$O/hdr.txt" 2>&1; rc=$?; r=$(tail -1 "$O/hdr.txt")
    if [ $rc = 0 ]; then chk PASS hdr "macOS ofrece HDR (${r%%,*})"
    elif sysctl -n kern.bootargs 2>/dev/null | grep -q 'nvgfbhdr=1'; then chk FAIL hdr "nvgfbhdr está puesto y no hay HDR: $r"
    else chk SKIP hdr "HDR no activado en este arranque (sin nvgfbhdr)"; fi
  else chk SKIP hdr "no se pudo preparar el programa (hdr-compilar.txt)"; fi
fi

# 8. apps: they open and do not crash; only what nobody confirmed yet is asked
caidas() { find "${NVG_CRASH_DIR:-$HOME/Library/Logs/DiagnosticReports}" /Library/Logs/DiagnosticReports -maxdepth 1 -type f -newer "$O/marca" \
  \( -name '*.ips' -o -name '*.crash' -o -name '*.panic' \) 2>/dev/null | sed 's|.*/||' | head -3 | tr '\n' ' '; }
app() {   # NAME PROCESS QUESTION open-arguments...: an app we opened is closed again; one that was open is left alone
  local n=$1 p=$2 q=$3 era c; shift 3
  [ -z "$MOTIVO" ] && { toca "app-$n" || { [ -n "$q" ] && toca "${q%%:*}"; }; } || return 0
  paso "$p"; era=$(pgrep -x "$p"); : > "$O/marca"
  open "$@" > "$O/app-$n.txt" 2>&1 || { chk SKIP "app-$n" "no se pudo abrir (¿no está instalada?)"; return 0; }
  sleep "$ESPERA"; c=$(caidas)
  if [ -n "$c" ]; then chk FAIL "app-$n" "informe de caída nuevo: $c"
  elif ! sano "abrir $p"; then chk FAIL "app-$n" "$MOTIVO"
  elif [ -z "$(pgrep -x "$p")" ]; then chk FAIL "app-$n" "se cerró sola"
  else chk PASS "app-$n" "se abre y no se cae"; [ -z "$q" ] || { toca "${q%%:*}" && pregunta "${q%%:*}" "${q#*:}"; }; fi
  [ -n "$era" ] || pkill -x "$p" 2>/dev/null
}
if [ $APPS = 1 ]; then
  # the clip the video apps play comes from the VideoToolbox load; make it if that load did not run this time
  v=$O/cargas/videotoolbox/avc1.mp4
  if [ ! -f "$v" ] && [ -z "$MOTIVO" ] && { toca app-video || toca app-navegador; } && f=$(fichero videotoolbox); then
    vuelta videotoolbox "$(limite "$f")" "$O/video-clip.txt"
  fi
  [ -f "$v" ] || v=
  app ajedrez Chess "" -a Chess
  # the only thing still to be seen by eye: the noise square over a map marker (fixed in the package, not confirmed)
  app mapas Maps "mapas-sin-ruido:En Mapas, acerca el zoom a un marcador: ¿se ve SIN cuadros de ruido?" -a Maps
  if [ -n "$v" ]; then
    cp "$v" "$O/video.mp4"
    cat > "$O/web.html" <<'HTML'
<!doctype html><meta charset=utf-8><title>xnu-nvg</title><body style="background:#111;color:#eee;font:16px sans-serif">
<p id=t>WebGL2</p><canvas id=c width=640 height=360></canvas> <video src=video.mp4 width=640 autoplay loop muted></video>
<script>const g=c.getContext('webgl2');if(!g)t.textContent='WebGL2 NO disponible';else{const d=g.getExtension('WEBGL_debug_renderer_info');
t.textContent='WebGL2: '+(d?g.getParameter(d.UNMASKED_RENDERER_WEBGL):'si')+' (el cuadro debe cambiar de color y el video moverse)';
let k=0;(function f(){k+=.02;g.clearColor(.5+.5*Math.sin(k),.5+.5*Math.sin(k+2),.5+.5*Math.sin(k+4),1);g.clear(g.COLOR_BUFFER_BIT);requestAnimationFrame(f)})()}</script>
HTML
    app video "QuickTime Player" "" -a "QuickTime Player" "$O/video.mp4"
    app navegador "Brave Browser" "" -a "Brave Browser" "$O/web.html"
  fi
  app ajustes "System Settings" "" "x-apple.systempreferences:com.apple.Displays-Settings.extension"
fi

# 9. the tools a user reaches for when something is wrong
if toca estado; then
  paso "xnvg estado"
  if bash "$XNVG" estado > "$O/estado.txt" 2>&1 || [ -s "$O/estado.txt" ]; then chk PASS estado "responde (estado.txt)"; else chk FAIL estado "xnvg estado no dice nada"; fi
fi
if toca informe; then
  paso "xnvg informe"; bash "$XNVG" informe > "$O/informe-salida.txt" 2>&1
  f=$(sed -n 's/.*informe en \(.*\.txt\).*/\1/p' "$O/informe-salida.txt" | tail -1)
  if [ -z "$f" ] || [ ! -s "$f" ]; then chk FAIL informe "xnvg informe no deja ningún archivo: $(tail -1 "$O/informe-salida.txt")"
  else
    serie=$(ioreg -rd1 -c IOPlatformExpertDevice 2>/dev/null | sed -n 's/.*"IOPlatformSerialNumber" = "\([^"]*\)".*/\1/p')
    u=${USER:-$(id -un)}
    if grep -qiw -- "$u" "$f"; then chk FAIL informe "lleva el nombre de usuario"
    elif [ ${#serie} -ge 3 ] && grep -qF -- "$serie" "$f"; then chk FAIL informe "lleva el número de serie"
    else chk PASS informe "sin usuario ni número de serie"; fi
    mv "$f" "$O/informe.txt"   # ours: not left on the Desktop
  fi
fi

# 10. what was installed: the .pkg holds what it should, and everything "xnvg volver" needs is there (nothing is run)
ST=${NVG_ESTADO:-/Library/Application Support/xnu-nvg/instalado.txt}
campo() { sed -n "s/^$1=//p" "$ST" 2>/dev/null | tail -1; }
if toca vuelta; then
  paso "volver atrás"
  if [ ! -r "$ST" ]; then chk SKIP vuelta "no se instaló con xnvg ni con el .pkg"
  elif [ "$(campo estado)" = incompleta ]; then chk FAIL vuelta "la instalación quedó a medias"
  else
    d=$(campo dir); bk=$(campo usbbak); k=0; mal=
    if [ ! -f "$d/vuelta-atras.txt" ]; then mal=" falta $d/vuelta-atras.txt;"
    else while IFS= read -r f; do case $f in */restore.sh) k=$((k + 1)); [ -f "$f" ] || mal="$mal falta $f;" ;; esac; done < "$d/vuelta-atras.txt"; fi
    [ -z "$bk" ] || { [ -f "$bk/config.plist" ] && [ -d "$bk/Kexts" ]; } || mal="$mal la copia de la USB está incompleta ($bk);"
    [ -n "$bk" ] || [ $k -gt 0 ] || mal="$mal no hay nada guardado para volver;"
    if [ -n "$mal" ]; then chk FAIL vuelta "${mal# }"; else chk PASS vuelta "$(campo version): copia de la USB y $k pasos para volver"; fi
  fi
fi
if toca pkg; then
  paso "el .pkg"; v=$(campo version); pkg=${NVG_PKG:-}
  [ -n "$pkg" ] || for f in "$HOME"/xnu-nvg-work/*/build/paquete/xnu-nvg-"${v:-?}".pkg; do [ -f "$f" ] && pkg=$f; done
  V=${NVG_VERIFICAR:-$X/tools/verificar_paquete.sh}
  if [ -z "$pkg" ] || [ ! -f "$pkg" ] || [ ! -f "$V" ]; then chk SKIP pkg "no está el .pkg de ${v:-lo instalado} en este Mac"
  elif ronda 600 bash "$V" "$pkg" > "$O/pkg.txt" 2>&1; then chk PASS pkg "${pkg##*/}: firmas y contenido bien (sin instalar)"
  else chk FAIL pkg "$(grep -E 'VERIFICAR (FAIL|MAL)' "$O/pkg.txt" | tail -2 | tr '\n' ' ' | cut -c1-200)"; fi
fi
if toca atascos; then
  k=$(registro 'eventMessage CONTAINS "present stall"' --start "$T0" | grep -c 'present stall')
  if [ "$k" = 0 ]; then chk PASS atascos "la pantalla no se atascó durante la prueba"; else chk FAIL atascos "$k avisos de pantalla atascada durante la prueba"; fi
fi

# the end: memory given back, no fault, the table and the verdict
if [ -z "$MOTIVO" ] && [ $SOLO = 0 ]; then
  sleep "$REPOSO"; r1=$(ws_mb); v1=$(vram_mb); d="VRAM $v0 -> $v1 MB, WindowServer $r0 -> $r1 MB (tope: +1024 MB cada uno)"
  if [ $((v1 - v0)) -gt 1024 ] || [ $((r1 - r0)) -gt 1024 ]; then chk FAIL memoria "no se devuelve: $d"; else chk PASS memoria "$d"; fi
  sano "el final"
fi
if [ -n "$MOTIVO" ]; then chk FAIL estabilidad "$MOTIVO"; else chk PASS estabilidad "0 Xid nuevos, WindowServer $w0"; fi
[ $SOLO = 1 ] || NVG_AFIRMACIONES=${NVG_AFIRMACIONES:-$PRUEBA/afirmaciones.tsv} bash "$PRUEBA/tabla.sh" "$O/checks.txt" > "$O/tabla.txt" 2>&1
nf=$(grep -c '^CHECK FAIL' "$O/checks.txt")
di "== resumen: $(grep -c '^CHECK PASS' "$O/checks.txt") PASS, $nf FAIL, $(grep -c '^CHECK SKIP' "$O/checks.txt") sin verificar"
grep '^CHECK FAIL' "$O/checks.txt"
sync
echo "Resultados: $O. Para avisar de un fallo: xnvg informe. Para repetir solo lo que falló: $0 --solo-fallos"
if [ "$nf" = 0 ] && grep -q '^CHECK PASS' "$O/checks.txt"; then di "VEREDICTO: APTO"; else di "VEREDICTO: NO APTO ($nf fallos)"; exit 1; fi
