S=/private/tmp/claude-501/s/609274332029/scratchpad/sp; . $S/ciclos_fn.sh
for i in $2; do
  quit; open $A; sleep 8; sh $S/foto.sh $1-carga$i-antes
  curl -s -m20 -X POST http://127.0.0.1:47831/api/native/operations -H 'Content-Type: application/json' -H 'x-strata-client: claude-test' -d '{"kind":"load","args":{"model":"qwen4-35b-a3b-ad-uncensored-iq2_xxs","resourceProfile":"work","vision":"no"}}' | head -c 60; echo
  sleep 15; sh $S/foto.sh $1-carga$i-15s; sleep 30; sh $S/foto.sh $1-carga$i-45s
  for k in $(seq 1 45); do curl -s -m5 -o /dev/null -w '%{http_code}' http://127.0.0.1:18500/v1/models | grep -qE '200|401' && break; sleep 5; done
  sleep 5; sh $S/foto.sh $1-carga$i-listo
  echo "$1 carga$i listo $(date +%T) motor $(pgrep -f 'local-cuda/strata --serve' | wc -l | tr -d ' ')" >> $S/pasos.txt
  if [ "$1" = B ]; then curl -s -m300 http://127.0.0.1:47831/v1/chat/completions -H 'Content-Type: application/json' -H 'x-strata-client: claude-test' -d '{"model":"qwen4-35b-a3b-ad-uncensored-iq2_xxs","messages":[{"role":"user","content":"Di hola."}],"max_tokens":100}' | head -c 80; echo; sh $S/foto.sh $1-carga$i-generado; fi
done
quit
