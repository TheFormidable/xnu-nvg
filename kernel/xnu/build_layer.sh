#!/usr/bin/env bash
# K0e: compile the XNU layer with the same flags as the RM unit whose headers each file includes, then report which
# of the RM's undefined symbols the layer now defines and which are still missing. Compilation only: nothing is linked
# into a kext, nothing is loaded.
# usage: build_layer.sh <ogkm-tree> <k0c-out> <out>
set -euo pipefail
T=$(cd "$1" && pwd); K=$(cd "$2" && pwd); mkdir -p "$3"; O=$(cd "$3" && pwd)
X=$(cd "$(dirname "$0")" && pwd)
if [ "$(uname -s)" = Darwin ]; then CC=(xcrun clang -arch x86_64 -mmacosx-version-min=13.0); NM=(xcrun nm)
else CC=(clang -target x86_64-apple-macos13); NM=(llvm-nm); fi
DROP='s/ -mcmodel=kernel//; s/ -mindirect-branch=[^ ]+//; s/ -mindirect-branch-register//; s/ -fcf-protection=[^ ]+//; s/ -mno-3dnow//'
flags_of() {  # the K0c compile flags of one RM unit
  grep -F " -c $1 " "$K/compile-lines.txt" | head -1 | sed -E 's/^__CC__ //; s/ -c [^ ]+\.c .*//' | sed -E "$DROP"
}
declare -A UNIT=(
  [os]=arch/nvalloc/unix/src/os.c
  [crypto]=src/libraries/libspdm/3.5.0/library/spdm_crypt_lib/libspdm_crypt_cert.c
  [nvswitch]=../common/nvswitch/kernel/nvswitch.c
  [nvlink]=../common/nvlink/kernel/nvlink/interface/nvlink_ioctl_entry.c
)
rm -rf "$O/obj"; mkdir -p "$O/obj"; : > "$O/errors.log"
cd "$T/src/nvidia"
n=0; fail=0
for f in "$X"/gen/*.c; do
  g=$(basename "$f" .c); g=${g#nvxnu_stubs_}
  fl=$(flags_of "${UNIT[$g]}")
  if eval "${CC[*]} -mkernel -DNV_UNIX $fl -I $T -I $X/include -Wno-unused-command-line-argument -Werror -c $f -o $O/obj/$(basename "$f" .c).o" 2>>"$O/errors.log"
  then n=$((n+1)); else fail=$((fail+1)); fi
done
echo "K0E layer compiled $n failed $fail"
for o in "$O"/obj/*.o; do "${NM[@]}" --defined-only -g "$o"; done | awk '{print $NF}' | sed 's/^_//' | sort -u > "$O/layer-defined.txt"
for o in "$O"/obj/*.o; do "${NM[@]}" -u "$o"; done | awk '{print $NF}' | sed 's/^_//' | sort -u > "$O/layer-undefined.txt"
comm -23 "$K/undefined.txt" "$O/layer-defined.txt" > "$O/rm-still-undefined.txt"
comm -13 "$K/undefined.txt" "$O/layer-defined.txt" > "$O/layer-extra.txt"
echo "K0E rm_undefined $(wc -l < "$K/undefined.txt") layer_defines $(comm -12 "$K/undefined.txt" "$O/layer-defined.txt" | wc -l) still_undefined $(wc -l < "$O/rm-still-undefined.txt") layer_extra $(wc -l < "$O/layer-extra.txt") layer_needs $(wc -l < "$O/layer-undefined.txt")"
