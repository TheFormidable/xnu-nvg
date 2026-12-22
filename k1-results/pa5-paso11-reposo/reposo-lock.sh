#!/bin/bash
S=/private/tmp/claude-501/s/710648400325/scratchpad; W=~/xnu-nvg-work
for i in $(seq 1 180); do l=$(sysctl -n vm.loadavg | cut -d' ' -f2); [ "${l%.*}" -lt 2 ] && mkdir $W/.gpu-lock 2>/dev/null && break; sleep 60; done
[ "$(cat $W/.gpu-lock/owner 2>/dev/null)" = "" ] || { echo "no lock / load alta ($l)"; exit 1; }
echo "hilo CUDA paso11 reposo" > $W/.gpu-lock/owner; echo "lock $(date +%T) load $l"
$S/reposo.sh
[ "$(cat $W/.gpu-lock/owner)" = "hilo CUDA paso11 reposo" ] && rm -rf $W/.gpu-lock && echo lock-freed
