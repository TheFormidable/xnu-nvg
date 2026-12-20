#!/bin/sh
# tools/vram/vram_cost.sh NVML_VRAM [env...]: runs mtl_cost (built next to this script) and samples nvml_vram every 2 s,
# so the card's "used" and this process's own share can be read for each stage. Arguments after the first are
# passed as environment to mtl_cost (e.g. NVG_RECOVER=0). Output: one line per sample.
here=$(cd "$(dirname "$0")" && pwd); nv=$1; shift
[ -x "$here/mtl_cost" ] || clang -fobjc-arc -framework Metal -framework Foundation "$here/mtl_cost.m" -o "$here/mtl_cost" || exit 1
env "$@" "$here/mtl_cost" > /tmp/mtl_cost.$$ 2>&1 &
p=$!
while kill -0 $p 2>/dev/null; do
    st=$(grep STAGE /tmp/mtl_cost.$$ | tail -1 | cut -d' ' -f2-3)
    m=$("$nv" 2>/dev/null)
    used=$(printf '%s\n' "$m" | sed -n 's/^memory: .*used \([0-9]*\).*/\1/p')
    own=$(printf '%s\n' "$m" | awk -v p=$p '$1==p {print $(NF-1); exit}')
    echo "stage=[$st] used=${used}MiB own=${own:-0}MiB"
    sleep 2
done
cat /tmp/mtl_cost.$$; rm -f /tmp/mtl_cost.$$
