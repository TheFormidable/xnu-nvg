#!/bin/sh
# nvgmetal_object: each variant in its own process, the control first (K1 ronda 35). usage: run_object_variants.sh <probes dir> <bundle> <out dir>
P=$1; B=$2; O=$3; mkdir -p "$O"
for v in const nogrid bytes cbuf idx0 private shared; do
  "$P/nvgmetal_object" "$B" "$P/nvgmetal_object.metallib" $v > "$O/$v.out" 2> "$O/$v.err"; echo "rc=$?" >> "$O/$v.out"
  grep -h "^NVGMETAL_OBJECT\|: left" "$O/$v.out"
  sleep 3
done
