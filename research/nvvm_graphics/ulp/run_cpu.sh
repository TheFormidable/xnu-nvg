#!/bin/bash
# CPU measurement of the probe built by build.sh: link the kernel objects, run them, print the table.
# usage: run_cpu.sh <build out dir>
set -euo pipefail
D=$(cd "$(dirname "$0")" && pwd); W=$1
clang-18 -shared -o "$W/cpu/kernels.so" "$W"/cpu/*.o -lm
clang-18 -O2 -rdynamic -o "$W/cpu_run" "$D/cpu_run.c" -ldl -lm -Wall
python3 -c "
import json, os
m = json.load(open('$W/manifest.json'))
print(' '.join(f\"{e['entry']} {e['fn']} {e['type']} {e['mode']}\" for e in m if os.path.exists('$W/cpu/' + e['entry'] + '.o')))" > "$W/args.txt"
"$W/cpu_run" "$W/cpu/kernels.so" $(cat "$W/args.txt") > "$W/cpu.jsonl"
python3 -I "$D/show.py" "$W/cpu.jsonl"
