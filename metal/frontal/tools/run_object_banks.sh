#!/bin/sh
# nvgmetal_object shared under NVG_S3_TASK_BANKS 0, 1, 3, 7 (K1 ronda 37: the task state's bank words). usage: run_object_banks.sh <probes dir> <bundle> <out dir>
P=$1; B=$2; O=$3; mkdir -p "$O"
for b in 1 3 7 0; do
  NVG_S3_TASK_BANKS=$b "$P/nvgmetal_object" "$B" "$P/nvgmetal_object.metallib" shared > "$O/banks$b.out" 2> "$O/banks$b.err"; echo "rc=$?" >> "$O/banks$b.out"
  echo "banks $b: $(grep -h '^NVGMETAL_OBJECT\|: left' "$O/banks$b.out" | tr '\n' ' ')"
  sleep 3
done
