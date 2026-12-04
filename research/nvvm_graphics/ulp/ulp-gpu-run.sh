#!/bin/bash
# research/nvvm_graphics/ulp/ulp-gpu-run.sh TAG [SECONDS] [entry-regex]: the ULP probe on the RTX 5050 (Mac).
# Every probe kernel (blobs.tgz from make_blobs.sh: 75 kernels with Metal precision, 70 with the bare MUFU lowering
# as _a) runs from its pipeline binary in its own process (gpu_run.c, no SPIR-V, no compiler, no hook), under the
# guard of pb/guard.sh (exit 10 on any WindowServer or NVRM/NVAccel fault-counter change). A failed submission or
# fence (exit 3) stops the remaining kernels. The outputs are judged by cpu_run --eval with the same inputs and code
# as the cloud's CPU run. Writes only under research/nvvm_graphics/ulp/runs/TAG.
# Results: runs/TAG/{env.txt, gpu.log, gpu.jsonl, table.txt}.
set -u
X=$(cd "$(dirname "$0")/../../.." && pwd)
U=$X/research/nvvm_graphics/ulp; P=$X/research/nvvm_graphics/pb
T=${1:?tag}; S=${2:-60}; RE=${3:-.}
D=$U/runs/$T
[ -e "$D" ] && { echo "ulp-gpu-run.sh: $D exists"; exit 2; }
[[ $(uname -s) == Darwin ]] || { echo "macOS required" >&2; exit 2; }
mkdir -p "$D/blobs" "$D/io" || exit 2
tar -xzf "$U/blobs.tgz" -C "$D/blobs" || exit 2
CC="xcrun --sdk macosx clang -arch x86_64"
$CC -std=c11 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers \
  -I"${NVG_VULKAN_INCLUDE:-$HOME/nullmoth-claude/build2/build/gpu-src/mesa/include}" "$U/gpu_run.c" -o "$D/gpu_run" || exit 2
$CC -O2 -o "$D/cpu_run" "$U/cpu_run.c" -lm || exit 2
ICD=$X/build/libnvg_vulkan.dylib
[ -f "$ICD" ] || { echo "no $ICD"; exit 2; }
# inputs: one file per kernel of the manifest (the _a variant reads its base kernel's)
grep -E "$RE" "$D/blobs/list.txt" > "$D/list.txt"
"$D/cpu_run" --inputs "$D/io" $(sed 's/_a / /' "$D/list.txt" | sort -u | tr '\n' ' ') || exit 2
. "$P/guard.sh"
{ echo "icd $(shasum -a256 "$ICD" | cut -c1-64)"; echo "blobs $(shasum -a256 "$U/blobs.tgz" | cut -c1-64)"
  echo "commit $(git -C "$X" rev-parse HEAD) $(git -C "$X" status --short | wc -l | tr -d ' ') dirty"; } > "$D/env.txt"
guard_begin "$D/env.txt"
rc_all=0
while read -r e fn ty md; do
  base=${e%_a}
  env __GL_SHADER_DISK_CACHE=0 "$X/s145/run_to.sh" "$S" "$D/gpu_run" "$ICD" "$D/blobs/$e" "$D/io/$base.in" "$D/io/$e.out" 20 \
    >> "$D/gpu.log" 2>&1
  rc=$?
  echo "$e rc=$rc $(grep "^ULP .*/$e " "$D/gpu.log" | tail -1 | cut -d' ' -f3-)"
  [ $rc = 0 ] || rc_all=$rc
  [ $rc = 3 ] && { echo "submission/fence failure: stopping"; break; }
done < "$D/list.txt"
guard_end "$D/env.txt"; g=$?
echo "rc $rc_all" >> "$D/env.txt"
"$D/cpu_run" --eval "$D/io" $(tr '\n' ' ' < "$D/list.txt") > "$D/gpu.jsonl"
python3 "$U/show.py" "$D/gpu.jsonl" > "$D/table.txt"
grep -c . "$D/table.txt"; awk '{ for (i = 1; i <= NF; i++) if ($i ~ /^fails=/) { split($i, a, "="); if (a[2] + 0 > 0) print } }' "$D/table.txt" | head -60
rm -rf "$D/io"   # 50 MB of inputs/outputs; gpu.jsonl keeps the verdicts and the worst cases
[ $g = 10 ] && exit 10
exit $rc_all
