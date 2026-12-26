#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Pruebas con los PÍXELES de apps reales (auditoría 17-dic, causa 4: las sondas propias pasan y las apps fallan).
# Abre apps de verdad con contenido conocido, hace la captura del sistema de pantalla completa (como Mayús+Cmd+3: lo que
# ve Isaac), recorta la ventana de la app y
# juzga los píxeles con nvgpix (pix_core.c / pix_eval.c). Sin sudo, sin instalar nada y sin reiniciar. Abre ventanas en
# pantalla: lo lanza Isaac y no hay que tocar el ratón mientras corre (unos 3 minutos).
#   tools/pixeles/apps_pixeles.sh [todo|preview|firefox|quicktime|textedit|ajedrez|calculadora|ajustes|angrybirds]...
#   tools/pixeles/apps_pixeles.sh bendecir DIR    guarda las capturas de DIR como referencia (oro/) de las apps sin patrón
# Qué detecta cada escena (líneas CHECK como tools/tanda; resumen en DIR/checks.txt):
#   preview     Vista Previa con recursos/patron.png: patrón entero, colores, sin parpadeo                     (MTL)
#   firefox     recursos/pagina.html: CSS, canvas 2D, WebGL y <video>, cada uno con código de cuadro que avanza:
#               panel visible, sin cuadro mezclado, colores, sin contenido viejo                               (GL, VID)
#   quicktime   vídeos H.264 y HEVC con el código de cuadro en la imagen: gris/negro, viejo, mezclado         (VID)
#   textedit    escena quieta sin parpadeo y que el texto cambiado llegue a la pantalla (refresco)             (MTL)
#   ajedrez     GL legacy: ni negro ni plano, sin parpadeo, igual que la referencia guardada                  (GL)
#   calculadora, ajustes: AppKit puro, igual que ajedrez                                                    (MTL)
#   angrybirds  juego Metal (si está): ninguna captura negra o plana                                         (MTL)
# Permisos: Grabación de pantalla para Terminal (screencapture) y, la primera vez, Automatización: macOS pregunta si Terminal
# puede controlar cada app (para darle a reproducir, cambiar el texto y cerrarlas sin guardar): aceptar.
set -u
H=$(cd "$(dirname "$0")" && pwd); X=$(cd "$H/../.." && pwd)
W=$HOME/xnu-nvg-work; B=$W/pixeles-bin; LOCK=$W/.gpu-lock
PATH=/usr/bin:/bin:/usr/sbin:/sbin:$PATH

if [ "${1:-}" = bendecir ]; then
  D=${2:?apps_pixeles.sh bendecir DIR}; mkdir -p "$H/oro"
  for c in "$D"/*/candidato.png; do [ -f "$c" ] || continue; n=$(basename "$(dirname "$c")"); cp "$c" "$H/oro/$n.png"; echo "oro/$n.png"; done
  echo "Sube tools/pixeles/oro/ a GitHub para que valga en las siguientes pruebas."; exit 0
fi

ESC="${*:-todo}"; [ "$ESC" = todo ] && ESC="preview firefox quicktime textedit ajedrez calculadora ajustes angrybirds"
R=$X/k1-results/pixeles-$(date +%Y%m%d-%H%M%S); mkdir -p "$R" "$B" || exit 2

# nvgpix: se compila aquí (clang de las Command Line Tools) si cambió el código
if [ ! -x "$B/nvgpix" ] || [ -n "$(find "$H" -maxdepth 1 \( -name '*.c' -o -name '*.h' -o -name '*.m' \) -newer "$B/nvgpix")" ]; then
  clang -fobjc-arc -O2 -Wall -o "$B/nvgpix" "$H/nvgpix.m" "$H/pix_core.c" "$H/pix_eval.c" \
    -framework Foundation -framework CoreGraphics -framework ImageIO 2>&1 | tee "$R/compilar.txt" | grep -E 'error' && exit 2
  clang -O2 -o "$B/pix_test" "$H/pix_test.c" "$H/pix_core.c" "$H/pix_eval.c" && "$B/pix_test" | tee -a "$R/compilar.txt" | grep -q PASS || { echo "autoprueba FAIL"; exit 2; }
fi
P=$B/nvgpix

# cerrojo de GPU (norma de Isaac 15-dic): nunca dos pruebas a la vez
mkdir "$LOCK" 2>/dev/null || { echo "Cerrojo ocupado por: $(cat "$LOCK/owner" 2>/dev/null) (desde $(stat -f %Sm "$LOCK" 2>/dev/null)). Espera y repite."; exit 1; }
echo "hilo «Validar con píxeles de apps reales»: apps_pixeles.sh $ESC ($(date +%T))" > "$LOCK/owner"
# volcado del drawable en NVGMetal (NVGMTLDiagDump.m): separa "la app dibujó mal" de "la composición lo estropeó"
touch /tmp/nvgmetal-dump-request
trap 'rm -rf "$LOCK"; rm -f /tmp/nvgmetal-dump-request' EXIT

cp -R "$H/recursos" "$R/recursos"
screencapture -x "$R/permiso.png" 2>/dev/null; [ -s "$R/permiso.png" ] || echo "AVISO: screencapture no puede capturar: da permiso de Grabación de pantalla a la app que lanza esto (Terminal)."
rm -f "$R/permiso.png"
{ sw_vers; uname -a; ioreg -l -w0 | grep -m1 -oE '"CFBundleIdentifier" = "com.theformidable[^"]*"'; } > "$R/entorno.txt" 2>&1

# captura PROCESO DIR N PAUSA: N capturas de la ventana más grande del proceso (nombre del ejecutable, no el traducido)
captura() {
  local app=$1 d=$2 n=$3 pausa=$4 id i pid
  mkdir -p "$d"; pid=$(pgrep -ox "$app"); LASTPID=$pid; [ -n "$pid" ] && id=$("$P" ventana "$pid" | cut -d' ' -f1)
  [ -n "${id:-}" ] || { echo "sin ventana de $app" > "$d/error.txt"; return 1; }
  # norma de Isaac 17-dic: la captura del sistema de pantalla completa (Mayús+Cmd+3), lo que él ve; nvgpix recorta la
  # ventana con ventana.txt (id ancho alto x y)
  "$P" ventana "$pid" > "$d/ventana.txt"
  for ((i = 0; i < n; i++)); do screencapture -x -m "$d/f$(printf %03d $i).png"; sleep "$pausa"; done
}
salir() { osascript -e "tell application \"$1\" to quit saving no" >/dev/null 2>&1; sleep 2; pkill -x "$1" 2>/dev/null; }
check() { tee -a "$R/checks.txt"; }
# drawables ESCENA: los volcados de NVGMetal del proceso de la escena (en /tmp o en el tmp de su contenedor)
drawables() {
  local e=$1 n=0 pat=0 f
  [ -n "${LASTPID:-}" ] || return
  mkdir -p "$R/$e/drawable"
  for f in /tmp/nvgmetal-frame-"$LASTPID"-*.nvgf "$HOME"/Library/Containers/*/Data/tmp/nvgmetal-frame-"$LASTPID"-*.nvgf; do
    [ -f "$f" ] || continue; n=$((n + 1)); mv "$f" "$R/$e/drawable/" 2>/dev/null || cp "$f" "$R/$e/drawable/"
  done 2>/dev/null
  for f in "$R/$e/drawable"/*.nvgf; do [ -f "$f" ] || continue; "$P" analiza "$f" > "$f.txt"; grep -q ' código ' "$f.txt" && pat=$((pat + 1)); done
  echo "INFO pixeles-$e-drawable — drawables de NVGMetal volcados $n, con patrón $pat (ver $e/drawable/*.txt)" | check
  LASTPID=
}
nolanza() { echo "CHECK SKIP $2 pixeles-$1 — $3" | check; }
oro() { "$P" recorta "$1" "$1/$(ls "$1" | grep '^f.*png$' | tail -1)" "$1/candidato.png" 2>/dev/null; }
app_quieta() {   # escena COMP APP ESPERA
  local e=$1 c=$2 a=$3 t=$4
  open -a "$a" || { nolanza "$e" "$c" "no se abre $a"; return; }
  sleep "$t"; open -a "$a"; sleep 1
  captura "$a" "$R/$e" 10 0.2 || { nolanza "$e" "$c" "sin ventana"; salir "$a"; return; }
  "$P" serie app "$R/$e" --comp "$c" --fila "pixeles-$e" --oro "$H/oro/$e.png" | check; oro "$R/$e"; drawables "$e"; salir "$a"
}

for e in $ESC; do
  echo "== $e"
  case $e in
  preview)
    open -a Preview "$R/recursos/patron.png"; sleep 4
    captura Preview "$R/preview" 12 0.2 && "$P" serie estatico "$R/preview" --esperado 1234 --comp MTL --fila pixeles-preview | check \
      || nolanza preview MTL "sin ventana de Vista Previa"
    drawables preview
    salir Preview ;;
  firefox)
    FX=$(ls -d /Applications/Firefox*.app 2>/dev/null | head -1); [ -n "$FX" ] || { nolanza firefox GL "Firefox no está en /Applications"; continue; }
    ya=$(pgrep -x firefox)
    open -a "$FX" "file://$R/recursos/pagina.html"; sleep 8
    captura firefox "$R/firefox" 20 0.1 && "$P" serie animado "$R/firefox" --paneles 4 --video 3 --fila pixeles-firefox \
      --etiquetas css:GL,canvas:GL,webgl:GL,video:VID | check || nolanza firefox GL "sin ventana de Firefox"
    drawables firefox
    [ -z "$ya" ] && salir firefox ;;
  quicktime)
    for v in h264 hevc; do
      open -a "QuickTime Player" "$R/recursos/video_$v.mp4"; sleep 3
      osascript -e 'tell application "QuickTime Player" to play front document' >/dev/null 2>&1 || { nolanza "quicktime-$v" VID "sin permiso de Automatización para QuickTime"; salir "QuickTime Player"; continue; }
      sleep 3   # los controles de QuickTime tapan la mitad de abajo hasta unos 2 s sin mover el ratón
      captura "QuickTime Player" "$R/quicktime-$v" 20 0.1 && "$P" serie animado "$R/quicktime-$v" --paneles 1 --video 0 --comp VID --fila "pixeles-quicktime-$v" | check \
        || nolanza "quicktime-$v" VID "sin ventana de QuickTime"
      drawables "quicktime-$v"; salir "QuickTime Player"
    done ;;
  textedit)
    printf 'NVG pixeles 1\n\nEl veloz murcielago hindu comia feliz cardillo y kiwi.\n' > "$R/recursos/texto.txt"
    open -a TextEdit "$R/recursos/texto.txt"; sleep 3
    if captura TextEdit "$R/textedit" 8 0.25; then
      "$P" serie app "$R/textedit" --comp MTL --fila pixeles-textedit | check
      if osascript -e 'tell application "TextEdit" to set text of front document to "NVG PIXELES 2 — CAMBIADO\n\n" & (text of front document)' >/dev/null 2>&1; then
        sleep 0.6; captura TextEdit "$R/textedit-cambio" 1 0
        cp "$R/textedit/ventana.txt" "$R/textedit-cambio/ventana.txt"
        a=$(ls "$R/textedit"/f*.png | tail -1); r=$("$P" compara "$a" "$R/textedit-cambio/f000.png" --ventana "$R/textedit/ventana.txt")
        f=$(echo "$r" | awk '/^distintos/ {print $2}')
        if [ ! -f "$R/textedit-cambio/f000.png" ]; then echo "CHECK SKIP MTL pixeles-textedit-refresco — sin captura (permiso de Grabación de pantalla)" | check
        elif [ -n "$f" ] && awk "BEGIN{exit !($f > 0.002)}"; then echo "CHECK PASS MTL pixeles-textedit-refresco — $r" | check
        else echo "CHECK FAIL MTL pixeles-textedit-refresco — el cambio no llegó a la pantalla en 0,6 s ($r)" | check; fi
      else nolanza textedit-refresco MTL "sin permiso de Automatización para TextEdit"; fi
    else nolanza textedit MTL "sin ventana de TextEdit"; fi
    drawables textedit
    salir TextEdit ;;
  ajedrez)     app_quieta ajedrez GL Chess 5 ;;
  calculadora) app_quieta calculadora MTL Calculator 3 ;;
  ajustes)     app_quieta ajustes MTL "System Settings" 4 ;;
  angrybirds)
    AB=$(ls -d /Applications/AngryBirds*.app 2>/dev/null | head -1); [ -n "$AB" ] || { nolanza angrybirds MTL "no está instalado"; continue; }
    n=$(basename "$AB" .app); open -a "$AB"; sleep 25
    captura "$n" "$R/angrybirds" 20 0.25 && "$P" serie juego "$R/angrybirds" --comp MTL --fila pixeles-angrybirds | check \
      || nolanza angrybirds MTL "sin ventana"
    drawables angrybirds
    salir "$n" ;;
  *) echo "escena desconocida: $e" ;;
  esac
done

# en el repo solo quedan checks y la última captura de cada escena (las series enteras, en $W/pixeles-ultimo)
rm -rf "$W/pixeles-ultimo"; cp -R "$R" "$W/pixeles-ultimo"
for d in "$R"/*/; do ls "$d" | grep -q '^f.*png$' || continue; l=$(ls "$d" | grep '^f.*png$' | tail -1); [ -f "$d/candidato.png" ] || "$P" recorta "$d" "$d/$l" "$d/ultima.png"; rm -f "$d"/f*.png; done   # al repo (público) solo la ventana, nunca la pantalla entera
rm -rf "$R/recursos"; find "$R" -name '*.nvgf' -delete
echo; echo "RESUMEN: $(grep -c ' PASS ' "$R/checks.txt") PASS, $(grep -c ' FAIL ' "$R/checks.txt") FAIL, $(grep -c ' SKIP ' "$R/checks.txt") SKIP -> $R/checks.txt"
grep ' FAIL ' "$R/checks.txt"
git -C "$X" add "$R" >/dev/null 2>&1 && git -C "$X" commit -qm "pixeles: resultados $(basename "$R")" >/dev/null 2>&1 \
  && git -C "$X" pull -q --rebase origin claude/nvga-24H241 >/dev/null 2>&1 && git -C "$X" push -q origin HEAD:claude/nvga-24H241 >/dev/null 2>&1 \
  && echo "Resultados subidos a GitHub." || echo "(resultados sin subir: quedan en $R)"
