#!/bin/bash
# Fotos y vídeos de lo que funciona, con la captura del sistema (Shift+Cmd+3 y Shift+Cmd+5).
# Uso: /bin/bash grabar.sh [número de escena para empezar]. Deja todo en ~/Desktop/evidencia-xnvg.
W=$HOME/xnu-nvg-work; D=$HOME/Desktop/evidencia-xnvg/$(date +%d%b-%H%M); LOCK=$W/.gpu-lock
LLAMA=$W/guia-motores2/llama.cpp/build/bin/llama-completion
MODELO=$HOME/Downloads/Qwen3.5-9B-Q4_K_M.gguf
DESDE=${1:-1}; N=0

mkdir "$LOCK" 2>/dev/null || { echo "La tarjeta está ocupada por: $(cat "$LOCK/owner" 2>/dev/null)"; exit 1; }
echo "grabación de Isaac (Dar visibilidad al driver) $(date)" > "$LOCK/owner"
mkdir -p "$D"; MARCA=$D/.marca
trap 'rm -rf "$LOCK"; rm -f "$MARCA"' EXIT; trap 'exit 130' INT TERM

tecla() { osascript -e "tell application \"System Events\" to key code $1 using {command down, shift down}" 2>/dev/null \
  || echo "  (sin permiso de Accesibilidad: púlsalo tú, Shift+Cmd+$2)"; }
ocultar() { osascript -e 'tell application "Terminal" to set miniaturized of front window to true' >/dev/null 2>&1; }
vram() { ioreg -r -c NVGAccelerator -d 1 -w0 | sed -n 's/.*"vramFreeBytes"[ ]*=[ ]*\([0-9]*\).*/\1/p' | head -1; }
# mueve al directorio de la escena las capturas nuevas del Escritorio
recoger() { find "$HOME/Desktop" -maxdepth 1 -type f -newer "$MARCA" \( -name '*.png' -o -name '*.mov' \) -print0 |
  while IFS= read -r -d '' f; do e=${f##*.}; i=1; while [ -e "$D/$1-$i.$e" ]; do i=$((i+1)); done; mv "$f" "$D/$1-$i.$e"; done; }

escena() { # nombre, app a abrir (o vacío), qué hacer
  N=$((N+1)); [ $N -ge "$DESDE" ] || return 0
  clear; printf '\n== Escena %s: %s ==\n%s\n\n' "$N" "$1" "$3"
  read -r -p "Enter para empezar, s para saltar: " r; [ "$r" != s ] || return 0
  touch "$MARCA"; sleep 1
  [ -z "$2" ] || open -a "$2" 2>/dev/null || echo "  (ábrela tú: no encontré $2)"
  read -r -p "Deja la escena a pantalla completa y bonita; vuelve aquí y pulsa Enter: "
  ocultar; sleep 6; tecla 20 3; sleep 2
  echo "Se abre la grabadora: pulsa Grabar, 15-20 s, para con Ctrl+Cmd+Esc."; tecla 23 5
  read -r -p "Cuando hayas parado el vídeo, Enter: "
  sleep 3; recoger "$(printf '%02d' $N)-$1"
  read -r -p "¿FPS o nota? (Enter si no): " nota
  echo "$N $1 | VRAM libre ahora: $(vram) bytes | $nota" >> "$D/notas.txt"
}

clear; echo "Cierra lo personal (app de Claude, correo, chats) y activa No molestar."; read -r -p "Enter cuando esté: "
{ sw_vers; sysctl -n machdep.cpu.brand_string; uname -v; } > "$D/notas.txt"

escena acerca-de-este-mac "System Information" "Menú Apple > Acerca de este Mac, con la RTX 5050 visible."
escena escritorio "" "Escritorio limpio con fondo bonito: abre Mission Control, mueve ventanas, cambia de espacio."
escena ajedrez Chess "Ajedrez girando el tablero."
escena angry-birds "" "Abre Angry Birds (Apple Arcade) y juega un tiro."
escena asphalt "" "Abre Asphalt y corre una carrera."
escena no-mans-sky "" "Abre No Man's Sky, entra al mundo y activa MetalFX ya dentro."
escena minecraft-vulkan "" "Última versión estable, API Vulkan, simulación 32 y chunks 32. Pulsa F3 para que se vean los FPS."
escena video "" "Un vídeo bonito a pantalla completa (sin derechos de terceros si va a publicarse)."

N=$((N+1))
if [ $N -ge "$DESDE" ] && [ -x "$LLAMA" ] && [ -f "$MODELO" ]; then
  clear; echo "== Escena $N: IA con CUDA (Qwen 9B en llama.cpp) =="
  echo "Aviso: la corrupción de RAM del 23-dic sigue sin causa; cargar un modelo grande es opcional."
  read -r -p "¿Cargar el modelo? (s/N): " r
  if [[ $r == [sS]* ]]; then
    touch "$MARCA"; sleep 1
    echo "Se abre la grabadora: pulsa Grabar, vuelve aquí y pulsa Enter."; tecla 23 5; read -r; clear
    "$LLAMA" -m "$MODELO" -ngl 30 -c 2048 -n 300 -no-cnv --no-warmup \
      -p "Explica en pocas frases por qué una GPU NVIDIA funcionando en macOS es interesante." 2> >(grep -v '^NVG_' >&2)
    sleep 1; tecla 20 3
    read -r -p "Para el vídeo (Ctrl+Cmd+Esc) y pulsa Enter: "; sleep 3; recoger "$(printf '%02d' $N)-ia-cuda"
  fi
fi
clear; echo "Listo. Todo está en: $D"; ls -lh "$D"; open "$D"
