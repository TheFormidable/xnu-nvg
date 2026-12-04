#!/usr/bin/env bash
# NVGAccelerator.kext, fase A2, on the Mac (SDK Kernel.framework). Compiles and links only: nothing is installed or
# loaded. Then it runs the two vtable checks against the real SDK headers (check_vtable_obj.py: the probe of the 14
# family bases, and the kext's own object) and lists the undefined symbols and what kextlibs says about them.
# usage: build_kext.sh <out>
set -euo pipefail
[ "$(uname -s)" = Darwin ] || { echo "build_kext.sh: macOS only (the cloud check is host_check.sh)"; exit 2; }
mkdir -p "$1"; O=$(cd "$1" && pwd)
X=$(cd "$(dirname "$0")" && pwd); A=$(cd "$X/.." && pwd)
SDK=$(xcrun --show-sdk-path)
ID=com.theformidable.xnu-nvg.NVGAccelerator; VERSION=0.2.0
KH="$SDK/System/Library/Frameworks/Kernel.framework/Headers"
CXX=(xcrun clang++ -arch x86_64 -mmacosx-version-min=13.0 -mkernel -DKERNEL -isystem "$KH" -I "$X" -std=gnu++17
     -fno-rtti -fno-exceptions -fapple-kext -O2 -Wall -Werror -Wno-inconsistent-missing-override
     -Wno-overloaded-virtual -Wno-unused-parameter -Wno-unused-command-line-argument)
mkdir -p "$O/obj"
"${CXX[@]}" -c "$X/NVGAccelerator.cpp" -o "$O/obj/NVGAccelerator.o" 2> >(tee "$O/compile.log" >&2)
"${CXX[@]}" -c "$X/nvga_gate.cpp" -o "$O/obj/nvga_gate.o" 2> >(tee -a "$O/compile.log" >&2)
# kmod_info as Xcode writes it for a C++ kext (A3: missing in A2's link, which would have left the kext unloadable)
cat > "$O/kmod_info.c" <<EOC
#include <mach/mach_types.h>
#include <mach/kmod.h>
extern kern_return_t _start(kmod_info_t *, void *);
extern kern_return_t _stop(kmod_info_t *, void *);
__attribute__((visibility("default"))) KMOD_EXPLICIT_DECL($ID, "$VERSION", _start, _stop)
__private_extern__ kmod_start_func_t *_realmain = 0;
__private_extern__ kmod_stop_func_t *_antimain = 0;
__private_extern__ int _kext_apple_cc = __APPLE_CC__;
EOC
xcrun clang -arch x86_64 -mmacosx-version-min=13.0 -mkernel -DKERNEL -isystem "$KH" -Wall -Werror \
    -c "$O/kmod_info.c" -o "$O/obj/kmod_info.o"
B="$O/NVGAccelerator.kext/Contents"
mkdir -p "$B/MacOS"
xcrun clang++ -arch x86_64 -mmacosx-version-min=13.0 -nostdlib -Xlinker -kext -lkmod -lkmodc++ -lcc_kext \
    "$O/obj"/*.o -o "$B/MacOS/NVGAccelerator"
sed -e "s/@BUNDLE_ID@/$ID/" -e "s/@VERSION@/$VERSION/" "$X/Info.plist.in" > "$B/Info.plist"
plutil -lint "$B/Info.plist"
xcrun nm -u "$B/MacOS/NVGAccelerator" | sort > "$O/undefined.txt"
xcrun nm -m "$B/MacOS/NVGAccelerator" | grep -q ' external _kmod_info$' || { echo "kmod_info missing"; exit 1; }
# D-K23 (K1): a kext must never define a name the kernel defines (memset, memcpy, strlen, printf...): the kernel's own
# calls would loop into it. NVGA defines only its C++ classes and the kmod glue.
BAD=$(xcrun nm -gU "$B/MacOS/NVGAccelerator" | awk '{print $3}' | grep -v -E '^__Z|^_kmod_info$|^_kmod_|^__realmain$|^__antimain$|^__kext_apple_cc$' || true)
[ -z "$BAD" ] || { echo "NVGA defines non-C++ globals the kernel may also define:"; echo "$BAD"; exit 1; }
kextlibs -xml -undef-symbols "$O/NVGAccelerator.kext" > "$O/kextlibs.txt" 2>&1 || true
CLASSES=$(sed -n '/#define NVGA_KEXT_CLASSES/,/^$/p' "$X/NVGAccelerator.h" | grep -o '[A-Za-z0-9]*=[A-Za-z0-9]*')
ARGS=(); for c in $CLASSES; do ARGS+=(--class "$c"); done
python3 -I "$A/tools/check_vtable_obj.py" "$A/interop/iofam2-25G342.json" "$X/gen/iofam2_25G342.h" \
    --sdk "$SDK" --cxx "xcrun clang++" --keep "$O/probe" | tee "$O/check-probe.txt"
python3 -I "$A/tools/check_vtable_obj.py" "$A/interop/iofam2-25G342.json" "$X/gen/iofam2_25G342.h" \
    --obj "$O/obj/NVGAccelerator.o" "${ARGS[@]}" | tee "$O/check-kext.txt"
echo "NVGA A2 built: $B ($(wc -l < "$O/undefined.txt") undefined symbols in $O/undefined.txt)"
