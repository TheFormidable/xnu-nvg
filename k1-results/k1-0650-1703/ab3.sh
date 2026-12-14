#!/bin/bash
# ab3.sh NAME [VAR=VAL]: Angry Birds 20 s from launch with a launchctl env var, stream of game + kernel NVGA + nvgvideo
N=$1; KV=${2:-}; mkdir -p $N; cd $N
P='process == "AngryBirdsReloaded" OR process == "VTDecoderXPCService" OR (process == "kernel" AND sender == "NVGAccelerator")'
/usr/bin/log stream --level debug --style compact --predicate "$P" > stream.txt 2>&1 & LS=$!
[ "$KV" ] && launchctl setenv "${KV%%=*}" "${KV#*=}"
sleep 2; date +%T > t0; open -a /Applications/AngryBirdsReloaded.app; sleep 20
osascript -e 'quit app "AngryBirdsReloaded"' >/dev/null 2>&1; sleep 4; pkill -x AngryBirdsReloaded 2>/dev/null
[ "$KV" ] && launchctl unsetenv "${KV%%=*}"; sleep 2; kill $LS
