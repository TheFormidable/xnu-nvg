#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Programa de la app «llama.cpp»: pide un modelo .gguf, arranca llama-server y abre el chat. Sin Terminal.
M=$(cd "$(dirname "$0")" && pwd -P); RES=$M/../Resources; P=8097
D="$HOME/Library/Application Support/xnu-nvg-llama"; mkdir -p "$D"; LOG=$HOME/Library/Logs/xnu-nvg-llama.log
di() { osascript -e "display dialog \"$1\" with title \"llama.cpp\" buttons {\"$2\"} default button 1" >/dev/null 2>&1; }
lsof -nP -iTCP:$P -sTCP:LISTEN >/dev/null 2>&1 && { open "http://127.0.0.1:$P/chat.html?api=http://127.0.0.1:$P"; exit 0; }
G=$(cat "$D/modelo" 2>/dev/null)
if [ -f "$G" ]; then
  b=$(osascript -e 'on run a' -e 'button returned of (display dialog "Modelo: " & item 1 of a with title "llama.cpp" buttons {"Cambiar modelo", "Abrir"} default button 2)' -e 'end run' "${G##*/}" 2>/dev/null)
  [ "$b" = Abrir ] || G=
else G=; fi
[ -n "$G" ] || { G=$(osascript -e 'POSIX path of (choose file with prompt "Elige un modelo .gguf")' 2>/dev/null) || exit 0; echo "$G" > "$D/modelo"; }
"$M/llama-server" -m "$G" -c 4096 -np 1 --host 127.0.0.1 --port $P --path "$RES/web" >"$LOG" 2>&1 & S=$!
trap 'kill $S 2>/dev/null' EXIT; trap 'exit 130' INT TERM HUP
osascript -e 'display notification "Cargando el modelo. La primera vez tarda varios minutos." with title "llama.cpp"' >/dev/null 2>&1
until curl -fs -o /dev/null "http://127.0.0.1:$P/health"; do kill -0 $S 2>/dev/null || { di "El motor no arrancó. Detalle en $LOG" "Cerrar"; exit 1; }; sleep 2; done
while :; do
  open "http://127.0.0.1:$P/chat.html?api=http://127.0.0.1:$P"
  b=$(osascript -e 'button returned of (display dialog "llama.cpp está funcionando. Pulsa Detener cuando termines." with title "llama.cpp" buttons {"Abrir el chat", "Detener"} default button 1)' 2>/dev/null)
  [ "$b" = "Abrir el chat" ] && kill -0 $S 2>/dev/null || break
done
