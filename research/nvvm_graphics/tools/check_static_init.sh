#!/bin/sh
# air2nvvm's air.static_init interpreter with a switch (28th K1: VideoToolbox's VTMTSComputeFunction refused with "a
# static initializer value that is not constant: switch"): fixtures/metal-src/static_switch.ll is special.air whose
# initializer switches on the function constant multiplier (1 -> 3, 2 -> 5, anything else -> 7); the kernel must
# multiply by that constant for each value. Cloud only; no NVIDIA library.
# usage: check_static_init.sh <air2nvvm command> [llvm-as]
set -eu
A=$1; AS=${2:-llvm-as-18}
here=$(cd "$(dirname "$0")" && pwd); R=$(cd "$here/.." && pwd)
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
"$AS" "$R/air2nvvm/fixtures/metal-src/static_switch.ll" -o "$t/ss.air"
bad=0
for c in 1:3 2:5 9:7 0:7; do
    m=${c%%:*}; want=${c#*:}
    "$A" "$t/ss.air" --entry specialize --fc multiplier=$m -o "$t/o$m.ll"
    if grep -q "mul i32 $want, " "$t/o$m.ll"; then echo "multiplier=$m: x$want ok"
    else bad=$((bad+1)); echo "FAIL multiplier=$m: no mul by $want"; fi
done
[ $bad = 0 ] && echo "STATIC_INIT PASS" || { echo "STATIC_INIT FAIL $bad"; exit 1; }
