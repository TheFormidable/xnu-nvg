#!/bin/bash
# Build and (with --run) run the GL1b probe on the Mac: Zink (gl/zink/build_zink.sh's tree) on gl/vkloader's
# libvulkan.1.dylib on NGI. CPU to build; --run does GPU work through the K1 stack (no install, no kext, no reboot).
#   gl/probe/build_probe_macos.sh WORK_DIR OUT_DIR [--run]
# WORK_DIR: build_zink.sh's work dir (WORK_DIR/mesa, WORK_DIR/build). Needs build/libnvg_ngi.dylib (native/build_ngi.sh)
# and OUT_DIR/libvulkan.1.dylib (gl/vkloader/build_macos.sh OUT_DIR). The probe finds libvulkan.1.dylib through its rpath
# (OUT_DIR), as Zink opens @rpath/libvulkan.1.dylib; libnvg_ngi.dylib is copied next to it.
set -euo pipefail
[[ $(uname -s) == Darwin ]] || { echo "macOS only" >&2; exit 2; }
[ $# -ge 2 ] || { echo "usage: $0 WORK_DIR OUT_DIR [--run]" >&2; exit 2; }
here=$(cd "$(dirname "$0")" && pwd); X=$(cd "$here/../.." && pwd)
W=$(cd "$1" && pwd); OUT=$(mkdir -p "$2" && cd "$2" && pwd); S=$W/mesa; B=$W/build
[ -s "$B/src/gallium/drivers/zink/libzink.a" ] || { echo "ZINK_PROBE_BUILD NO_ZINK: run gl/zink/build_zink.sh $W" >&2; exit 2; }
[ -f "$OUT/libvulkan.1.dylib" ] || { echo "ZINK_PROBE_BUILD NO_VKLOADER: run gl/vkloader/build_macos.sh $OUT" >&2; exit 2; }
cp -f "$X/build/libnvg_ngi.dylib" "$OUT/"
inc=""
for d in include src src/gallium/include src/gallium/auxiliary src/gallium/drivers/zink src/compiler src/compiler/nir src/mapi src/mesa src/util; do
  inc="$inc -I$S/$d -I$B/$d"
done
# meson builds libzink.a's dependencies only for a final GL library, which this platform does not have: build them by name
PATH="$HOME/Library/Python/3.9/bin:$PATH" ninja -C "$B" src/c11/impl/libmesa_util_c11.a src/util/blake3/libblake3.a \
  src/util/libmesa_util_clflush.a src/util/libmesa_util_clflushopt.a src/util/libmesa_util_simd.a src/util/libmesa_util.a src/util/libxmlconfig.a \
  src/compiler/libcompiler.a src/compiler/nir/libnir.a src/compiler/spirv/libvtn.a src/vulkan/util/libvulkan_util.a \
  src/gallium/auxiliary/libgallium.a src/gallium/auxiliary/libgalliumvl_stub.a
# every archive of the Zink build (ld64 resolves across archives in any order); the GL front end is not needed here
libs=$(cd "$B" && find src -name '*.a' ! -path '*/tests/*' | sed "s|^|$B/|" | tr '\n' ' ')
# Mesa's headers need the defines the Zink build itself was compiled with (HAVE_PTHREAD, HAVE_STRUCT_TIMESPEC, ...), and
# the same ones keep struct layouts equal between the probe and libzink.a: take them from meson's compile_commands.json
defs=()
while IFS= read -r d; do defs+=("$d"); done < <(python3 -I -c 'import json,shlex,sys
for e in json.load(open(sys.argv[1])):
    if e["file"].endswith("zink_screen.c"):
        print("\n".join(a for a in shlex.split(e["command"]) if a.startswith("-D"))); break' "$B/compile_commands.json")
[ ${#defs[@]} -gt 0 ] || { echo "ZINK_PROBE_BUILD NO_DEFINES: no zink_screen.c command in $B/compile_commands.json" >&2; exit 2; }
xcrun --sdk macosx clang -arch "$(uname -m)" -std=gnu11 -O1 -g "${defs[@]}" $inc -c "$here/zink_probe.c" -o "$OUT/zink_probe.o"
xcrun --sdk macosx clang++ -arch "$(uname -m)" "$OUT/zink_probe.o" $libs -lz -lexpat \
  -framework Foundation -framework IOSurface -framework QuartzCore -framework Metal -framework CoreFoundation \
  -Wl,-rpath,"$OUT" -o "$OUT/zink_probe"
echo "ZINK_PROBE_BUILD PASS $OUT/zink_probe"
if [ "${3:-}" = "--run" ]; then
  [[ $(id -u) != 0 ]] || { echo "refusing to run as root" >&2; exit 2; }
  "$OUT/zink_probe" 2>&1 | tee "$OUT/zink_probe.log"
fi
