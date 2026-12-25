S=/private/tmp/claude-501/s/609274332029/scratchpad/sp
A=$HOME/xnu-nvg-work/wt-strata/app/desktop/src-tauri/target/release/bundle/macos/Strata.app
K=WebKitDebugAcceleratedDrawingEnabled; L=$HOME/xnu-nvg-work/.gpu-lock
quit(){ p=$(pgrep -x strata-desktop); [ -n "$p" ] && kill $p; sleep 6; p=$(pgrep -x strata-desktop); [ -n "$p" ] && kill -9 $p; sleep 4; }
pgrep -x strata-desktop && { echo "Strata en uso"; exit 1; }
mkdir $L && echo "strata-global $$ $(date)" > $L/owner || exit 1
restore(){ quit; defaults delete -g $K 2>/dev/null; defaults write ai.strata.desktop $K -bool false; rm $L/owner; rmdir $L; echo "restaurado: strata=$(defaults read ai.strata.desktop $K) global=$(defaults read -g $K 2>&1 | grep -c 'does not exist')"; }
trap restore EXIT
caffeinate -dims -w $$ &
defaults delete ai.strata.desktop $K; defaults write -g $K -bool false
echo "puesto: global=$(defaults read -g $K)"; defaults read ai.strata.desktop $K 2>/dev/null
for i in 1 2 3; do
  quit; open $A; sleep 8; sh $S/foto.sh G-carga$i-antes
  curl -s -m20 -X POST http://127.0.0.1:47831/api/native/operations -H 'Content-Type: application/json' -H 'x-strata-client: claude-test' -d '{"kind":"load","args":{"model":"qwen4-35b-a3b-ad-uncensored-iq2_xxs","resourceProfile":"work","vision":"no"}}' | head -c 80; echo
  sleep 15; sh $S/foto.sh G-carga$i-15s; sleep 30; sh $S/foto.sh G-carga$i-45s
  ok=no; for k in $(seq 1 45); do curl -s -m5 -o /dev/null -w '%{http_code}' http://127.0.0.1:18500/v1/models | grep -qE '200|401' && { ok=si; break; }; sleep 5; done
  sleep 5; sh $S/foto.sh G-carga$i-listo; echo "carga$i motor_listo=$ok"
  curl -s -m200 http://127.0.0.1:47831/v1/chat/completions -H 'Content-Type: application/json' -H 'x-strata-client: claude-test' -d '{"model":"qwen4-35b-a3b-ad-uncensored-iq2_xxs","messages":[{"role":"user","content":"Di hola."}],"max_tokens":100}' | head -c 80; echo; sh $S/foto.sh G-carga$i-generado
done
