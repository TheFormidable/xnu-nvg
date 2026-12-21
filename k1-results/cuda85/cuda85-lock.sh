#!/bin/bash
S=/private/tmp/claude-501/s/710648400325/scratchpad; W=~/xnu-nvg-work; ok=0
for i in $(seq 1 120); do mkdir $W/.gpu-lock 2>/dev/null && { ok=1; break; }; sleep 60; done
[ $ok = 1 ] || { echo "BUSY $(cat $W/.gpu-lock/owner)"; exit 1; }
echo "hilo CUDA cuda85" > $W/.gpu-lock/owner; echo "lock $(date +%T)"
$S/cuda85.sh; echo "script rc=$?"
rm -f /Users/Shared/xnu-nvg/cuda-gpu-ok
[ "$(cat $W/.gpu-lock/owner)" = "hilo CUDA cuda85" ] && rm -rf $W/.gpu-lock && echo lock-freed
