#!/usr/bin/env bash
# K0e: compile the XNU layer with the same flags as the RM unit whose headers each file includes, then report which
# of the RM's undefined symbols the layer now defines and which are still missing. Compilation only: nothing is linked
# into a kext, nothing is loaded.
# usage: build_layer.sh <ogkm-tree> <k0c-out> <out> <firmware-profile.h> <driver-version>
set -euo pipefail
T=$(cd "$1" && pwd); K=$(cd "$2" && pwd); mkdir -p "$3"; O=$(cd "$3" && pwd)
FW_PROFILE=$(cd "$(dirname "$4")" && pwd)/$(basename "$4")
VER=$5
[ -s "$FW_PROFILE" ] || { echo "missing generated firmware profile: $FW_PROFILE" >&2; exit 2; }
case "$VER" in 620.70.06|620.85.02) ;; *) echo "unsupported driver version: $VER" >&2; exit 2;; esac
FW_PROFILE_DIR_Q=$(printf '%q' "$(dirname "$FW_PROFILE")")
X=$(cd "$(dirname "$0")" && pwd)
if [ "$(uname -s)" = Darwin ]; then CC=(xcrun clang -arch x86_64 -mmacosx-version-min=13.0); NM=(xcrun nm)
else CC=(clang -target x86_64-apple-macos13); NM=(llvm-nm); fi
DROP='s/ -mcmodel=kernel//; s/ -mindirect-branch=[^ ]+//; s/ -mindirect-branch-register//; s/ -fcf-protection=[^ ]+//; s/ -mno-3dnow//'
flags_of() {  # the K0c compile flags of one RM unit
  grep -F " -c $1 " "$K/compile-lines.txt" | head -1 | sed -E 's/^__CC__ //; s/ -c [^ ]+\.c .*//' | sed -E "$DROP"
}
# the RM unit each kind of layer file borrows its flags from (a function, not an associative array: macOS /bin/bash is 3.2)
unit() {
  case "$1" in
    os) echo arch/nvalloc/unix/src/os.c ;;
    crypto) echo src/libraries/libspdm/3.5.0/library/spdm_crypt_lib/libspdm_crypt_cert.c ;;
    nvswitch) echo ../common/nvswitch/kernel/nvswitch.c ;;
    nvlink) echo ../common/nvlink/kernel/nvlink/interface/nvlink_ioctl_entry.c ;;
    *) echo "build_layer.sh: no RM unit for '$1'" >&2; return 1 ;;
  esac
}
rm -rf "$O/obj" "$O/failed.txt"; mkdir -p "$O/obj"; : > "$O/errors.log"
cd "$T/src/nvidia"
n=0; fail=0
unit_of() {  # generated stubs by their suffix; hand-written files by name (fabric files use the library's flags)
  case "$1" in
    nvxnu_stubs_*) unit "${1#nvxnu_stubs_}" ;;
    nvxnu_fabric_nvlink) unit nvlink ;;
    nvxnu_fabric_nvswitch) unit nvswitch ;;
    *) unit os ;;
  esac
}
. "$X/../../tools/pjobs.sh"
# one unit: compiles in the pool; a failure goes to failed.txt, a success leaves its object (counted after par_wait)
unit1() {
  local f=$1 b fl
  b=$(basename "$f" .c)
  fl=$(flags_of "$(unit_of "$b")") || { echo "$f" >> "$O/failed.txt"; return 0; }
  eval "${CC[*]} -mkernel -DNV_UNIX $fl -I $T -I $X/include -I $X/src -I $FW_PROFILE_DIR_Q -DNVXNU_FW_VERSION=\\\"$VER\\\" -Wall -Wno-unused-command-line-argument -Werror -c $f -o $O/obj/$b.o" 2>>"$O/errors.log" \
    || echo "$f" >> "$O/failed.txt"
}
units=0
for f in "$X"/gen/*.c "$X"/src/*.c; do par unit1 "$f"; units=$((units+1)); done
par_wait || true
bad=0; if [ -f "$O/failed.txt" ]; then bad=$(wc -l < "$O/failed.txt"); fi; n=$((n+units-bad)); fail=$((fail+bad))
if [ "$(uname -s)" = Darwin ]; then  # D-K17: the XNU side only compiles against Kernel.framework
  KH="$(xcrun --show-sdk-path)/System/Library/Frameworks/Kernel.framework/Headers"  # -mkernel does not add it
  if xcrun clang -arch x86_64 -mmacosx-version-min=13.0 -mkernel -DKERNEL -isystem "$KH" -I "$X/include" -Wall -Werror \
       -c "$X/kpi/nvxnu_kpi_xnu.c" -o "$O/obj/nvxnu_kpi_xnu.o" 2>>"$O/errors.log"
  then n=$((n+1)); else fail=$((fail+1)); echo "$X/kpi/nvxnu_kpi_xnu.c" >> "$O/failed.txt"; fi
  if xcrun clang++ -arch x86_64 -mmacosx-version-min=13.0 -mkernel -std=gnu++17 -fno-rtti -fno-exceptions \
       -fapple-kext -DKERNEL -isystem "$KH" -I "$X/include" -Wall -Werror \
       -c "$X/kpi/nvxnu_kpi_iokit.cpp" -o "$O/obj/nvxnu_kpi_iokit.o" 2>>"$O/errors.log"
  then n=$((n+1)); else fail=$((fail+1)); echo "$X/kpi/nvxnu_kpi_iokit.cpp" >> "$O/failed.txt"; fi
  if xcrun clang++ -arch x86_64 -mmacosx-version-min=13.0 -mkernel -std=gnu++17 -fno-rtti -fno-exceptions \
       -fapple-kext -DKERNEL -isystem "$KH" -I "$X/include" -Wall -Werror \
       -c "$X/kpi/nvxnu_service.cpp" -o "$O/obj/nvxnu_service.o" 2>>"$O/errors.log"  # K0f: the IOService
  then n=$((n+1)); else fail=$((fail+1)); echo "$X/kpi/nvxnu_service.cpp" >> "$O/failed.txt"; fi
  if xcrun clang++ -arch x86_64 -mmacosx-version-min=13.0 -mkernel -std=gnu++17 -fno-rtti -fno-exceptions \
       -fapple-kext -DKERNEL -isystem "$KH" -I "$X/include" -Wall -Werror \
       -c "$X/kpi/nvxnu_userclient.cpp" -o "$O/obj/nvxnu_userclient.o" 2>>"$O/errors.log"  # K0f: the RMT user client
  then n=$((n+1)); else fail=$((fail+1)); echo "$X/kpi/nvxnu_userclient.cpp" >> "$O/failed.txt"; fi
  if xcrun clang++ -arch x86_64 -mmacosx-version-min=13.0 -mkernel -std=gnu++17 -fno-rtti -fno-exceptions \
       -fapple-kext -DKERNEL -isystem "$KH" -I "$X/include" -Wall -Werror \
       -c "$X/kpi/nvxnu_uvm_service.cpp" -o "$O/obj/nvxnu_uvm_service.o" 2>>"$O/errors.log"  # K-UVM U3: XnuNvgUVM
  then n=$((n+1)); else fail=$((fail+1)); echo "$X/kpi/nvxnu_uvm_service.cpp" >> "$O/failed.txt"; fi
fi
echo "K0E layer compiled $n failed $fail"
for o in "$O"/obj/*.o; do "${NM[@]}" --defined-only -g "$o"; done | awk '{print $NF}' | sed 's/^_//' | sort -u > "$O/layer-defined.txt"
for o in "$O"/obj/*.o; do "${NM[@]}" -u "$o"; done | awk '{print $NF}' | sed 's/^_//' | sort -u > "$O/layer-undefined.txt"
comm -23 "$K/undefined.txt" "$O/layer-defined.txt" > "$O/rm-still-undefined.txt"
comm -13 "$K/undefined.txt" "$O/layer-defined.txt" > "$O/layer-extra.txt"
# what the layer itself needs from outside: neither the layer nor the RM defines it (nvxnu_kpi_* and libkern)
if [ ! -f "$K/defined.txt" ] && [ -f "$K/nv-kernel-macho.o" ]; then  # K0c with ld -r (the Mac) wrote no defined.txt
  "${NM[@]}" --defined-only -g "$K/nv-kernel-macho.o" | awk '{print $NF}' | sed 's/^_//' | sort -u > "$O/rm-defined.txt"
else
  cp "$K/defined.txt" "$O/rm-defined.txt"
fi
sort -u "$O/layer-defined.txt" "$O/rm-defined.txt" | comm -23 "$O/layer-undefined.txt" - > "$O/layer-needs.txt"
# on the Mac the XNU side is compiled too: what is left in layer-needs.txt is what XNU must export
echo "K0E rm_undefined $(wc -l < "$K/undefined.txt") layer_defines $(comm -12 "$K/undefined.txt" "$O/layer-defined.txt" | wc -l) still_undefined $(wc -l < "$O/rm-still-undefined.txt") layer_extra $(wc -l < "$O/layer-extra.txt") layer_needs $(wc -l < "$O/layer-needs.txt") ($(grep -c '^nvxnu_kpi_' "$O/layer-needs.txt") kpi)"
