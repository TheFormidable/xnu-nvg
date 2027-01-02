#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Programa de las apps «Basalt» y «PolyStrata» (@MOTOR@): la primera vez baja Python, el código de la rama del fork y el
# motor (el que lleva la app en Resources/motor o, si no, el de su Release); luego pide un modelo, arranca el servidor local y abre la página. CUDA lo dejó listo arranque.
M=$(cd "$(dirname "$0")" && pwd -P); RES=$M/../Resources; MOTOR=@MOTOR@
R=/Users/Shared/xnu-nvg-motores/xnu-nvg
D="$HOME/Library/Application Support/xnu-nvg-$MOTOR"; LOG=$HOME/Library/Logs/xnu-nvg-$MOTOR.log
case $MOTOR in
  Basalt) REPO=basalt BRANCH=macos-intel-354283a PKG=basalt BIN=basalt PORT=8934 TIPO=".basalt" ;;
  PolyStrata) REPO=PolyStrata BRANCH=experimental/macos-intel-cuda-739e18e PKG=strata-poly BIN=strata-poly PORT=8095 TIPO=".gguf de Qwen3.5" ;;
  *) exit 2 ;;
esac
URL=http://127.0.0.1:$PORT/
[ $MOTOR = Basalt ] || URL="http://127.0.0.1:8096/chat.html?api=http://127.0.0.1:$PORT&model=qwen3.5-9b"
di() { osascript -e "display dialog \"$1\" with title \"$MOTOR\" buttons {\"$2\"} default button 1" >/dev/null 2>&1; }
libre() { ! lsof -nP -iTCP:$1 -sTCP:LISTEN >/dev/null 2>&1; }
libre $PORT || { di "El puerto $PORT ya está en uso: ¿el motor ya está abierto?" "Vale"; exit 1; }
instalar() {
  mkdir -p "$D" || return 1
  curl -fL --retry 3 -o "$D/python.tar.gz" "https://github.com/astral-sh/python-build-standalone/releases/download/20261009/cpython-3.12.15%2B20261009-x86_64-apple-darwin-install_only.tar.gz" || return 1
  [ "$(shasum -a 256 "$D/python.tar.gz" | cut -d' ' -f1)" = 4c84ef5abe4bc145646175fce9b881936d60126b9a3f9a24c6308e2d035ca5c6 ] || { echo "SHA-256 de Python no coincide"; return 1; }
  rm -rf "$D/python" "$D/venv" "$D/src" "$D/$PKG"; tar -xzf "$D/python.tar.gz" -C "$D" && rm "$D/python.tar.gz" || return 1
  git clone -q --depth 1 -b $BRANCH https://github.com/TheFormidable/$REPO "$D/src" || return 1
  local u=https://github.com/TheFormidable/$REPO/releases/download/mac-intel-0.1 t=$PKG-macos-x86_64.tar.gz
  [ ! -f "$RES/motor/$t" ] || { u=$(cd "$RES/motor" && pwd -P); u="file://${u// /%20}"; }
  curl -fL --retry 3 -o "$D/$t" "$u/$t" && curl -fL --retry 3 -o "$D/SHA256SUMS" "$u/SHA256SUMS" || return 1
  [ "$(shasum -a 256 "$D/$t" | cut -d' ' -f1)" = "$(awk -v f=$t '{sub(/^\*/,"",$2)} $2==f{print $1}' "$D/SHA256SUMS")" ] || { echo "SHA-256 del motor no coincide"; return 1; }
  tar -xzf "$D/$t" -C "$D" && rm "$D/$t" && ln -sfn "$R/build" "$D/$PKG/cuda" || return 1
  "$D/python/bin/python3" -m venv "$D/venv" || return 1
  if [ $MOTOR = Basalt ]; then
    "$D/venv/bin/pip" install -q numpy==2.5.3 jinja2==3.1.6 markupsafe==3.0.3 regex==2026.9.10 pyyaml==6.0.3 tqdm==4.70.1 pillow==13.0.0 pypdf==7.0.1 psutil==7.2.2
  else
    "$D/venv/bin/pip" install -q -r "$D/src/terminal/requirements.txt"
  fi
}
# Basalt está hecho solo para la serie RTX 50 (compute 12.x; lo decidió su autor). Si la tarjeta no contesta, se intenta.
if [ $MOTOR = Basalt ]; then
  c=$("$R/vendor-local/cuda-sdk/bin/__nvcc_device_query" 2>/dev/null); c=${c%%,*}
  case $c in ''|12[0-9]) ;; *) di "Basalt solo funciona con tarjetas RTX 50 (así lo hizo su autor) y esta es de compute ${c%?}.${c#${c%?}}. Usa llama.cpp, Ollama, Strata o PolyStrata, que sirven para todas las series." "Cerrar"; exit 1 ;; esac
fi
if [ ! -f "$D/listo" ]; then
  osascript -e "display dialog \"Solo la primera vez se instala $MOTOR (Python, su código y el motor, unos 300 MB).\" with title \"$MOTOR\" buttons {\"Cancelar\",\"Instalar\"} default button 2 cancel button 1" >/dev/null 2>&1 || exit 0
  osascript -e "display notification \"Instalando…\" with title \"$MOTOR\"" >/dev/null 2>&1
  instalar >"$LOG" 2>&1 || { di "No se pudo instalar. El detalle está en $LOG" "Cerrar"; exit 1; }
  touch "$D/listo"
fi
G=$(cat "$D/modelo" 2>/dev/null)
if [ -e "$G" ]; then
  b=$(osascript -e 'on run a' -e 'button returned of (display dialog "Modelo: " & item 1 of a with title item 2 of a buttons {"Cambiar modelo", "Abrir"} default button 2)' -e 'end run' "${G##*/}" $MOTOR 2>/dev/null)
  [ "$b" = Abrir ] || G=
else G=; fi
[ -n "$G" ] || { G=$(osascript -e "POSIX path of (choose file with prompt \"Elige un modelo $TIPO\")" 2>/dev/null) || exit 0; G=${G%/}; echo "$G" > "$D/modelo"; }
osascript -e "display notification \"Cargando el modelo, puede tardar unos minutos.\" with title \"$MOTOR\"" >/dev/null 2>&1
H=
if [ $MOTOR = Basalt ]; then
  cd "$D/src" && { "$D/venv/bin/python" -m serve.server --port $PORT --model "$G" --engine-bin "$D/$PKG/bin/$BIN" --gpu 0 --kv int8 --vram-reserve-mib 700 --max-context 8192 >"$LOG" 2>&1 & S=$!; }
else
  W=$D/trabajo/$(basename "$G" .gguf)
  { [ -f "$W/tokenizer/vocab.json" ] || "$D/venv/bin/python" "$D/src/terminal/tools/strata_tokenizer.py" --gguf "$G" --out "$W"; } >"$LOG" 2>&1
  mkdir -p "$W"; "$D/venv/bin/python" - "$W/run.json" "$D/$PKG/bin/$BIN" "$G" "$D/src" "$W/tokenizer" <<'PY'
import json, sys
out, exe, model, root, tok = sys.argv[1:]
json.dump({"exe": exe, "cwd": root, "tokenizer": tok, "arch": "qwen35", "model_name": "qwen3.5-9b", "cors_origins": ["http://127.0.0.1:8096"],   # the chat page is served on its own port
          
           "args": ["--model", model, "--max-context", "4096", "--prompt-batch", "32", "--threads", "6", "--no-draft"]},
          open(out, "w"), indent=1)
PY
  cd "$D/src/terminal" && { "$D/venv/bin/python" -m serve.server --engine strata --config "$W/run.json" --port $PORT >>"$LOG" 2>&1 & S=$!; }
  "$D/venv/bin/python" -m http.server 8096 --bind 127.0.0.1 -d "$RES/web" >/dev/null 2>&1 & H=$!
fi
trap 'pkill -P $S 2>/dev/null; kill $S $H 2>/dev/null' EXIT; trap 'exit 130' INT TERM HUP
until curl -fs -o /dev/null "http://127.0.0.1:$PORT/"; do kill -0 $S 2>/dev/null || { di "El motor no arrancó. Detalle en $LOG" "Cerrar"; exit 1; }; sleep 2; done
while :; do
  open "$URL"
  b=$(osascript -e "button returned of (display dialog \"$MOTOR está funcionando. Pulsa Detener cuando termines.\" with title \"$MOTOR\" buttons {\"Abrir de nuevo\", \"Detener\"} default button 1)" 2>/dev/null)
  [ "$b" = "Abrir de nuevo" ] && kill -0 $S 2>/dev/null || break
done
