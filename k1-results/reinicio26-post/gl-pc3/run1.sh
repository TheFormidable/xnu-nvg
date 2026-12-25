#!/bin/bash
# run1.sh NAME [ENV...]: glwin with a capture of its window
S=$(dirname "$0"); O=$1; shift; out=$O.txt
env "$@" "$S/glwin" 300 > "$out" 2>&1 & P=$!
for i in $(seq 1 60); do w=$(grep -o 'wid=[0-9]*' "$out" | cut -d= -f2); [ -n "$w" ] && break; sleep 0.5; done
[ -n "$w" ] && screencapture -x -o -l "$w" "$O.png" 2>>"$out"
wait $P; echo "rc=$?" >> "$out"
[ -f "$O.png" ] && python3 -I -c '
import sys,subprocess
' 2>/dev/null
