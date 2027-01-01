#!/bin/bash
# Build NVGMetal.bundle on the Mac (CPU only: nothing is loaded, installed or run on the GPU).
#   metal/frontal/build_macos.sh OUT_DIR
# Writes OUT_DIR/NVGMetal.bundle: the frontal (Objective-C, ARC), nvg-core, the shader compiler (nvg_shader, NVIDIA's
# compiler reached through NGI, libair2nvvm with LLVM linked in) and NGI; Resources/templates and Resources/dp-templates
# (air2nvvm's GLVC templates and the device templates); Contents/MacOS/libnvg_vulkan.dylib, a link to this checkout's
# build/libnvg_vulkan.dylib (NGI opens it by its real path, next to its manifest and vendor closure).
# Needs build/libair2nvvm.a (shader/nvvm_graphics/air2nvvm/build_macos.sh) and Vulkan headers (NVG_VULKAN_INCLUDE, or
# the path the other Mac scripts use). Installing the bundle (/Library/GPUBundles) is a separate step that needs sudo.
set -euo pipefail
[[ $(uname -s) == Darwin ]] || { echo "macOS only" >&2; exit 2; }
[ $# -eq 1 ] || { echo "usage: $0 OUT_DIR" >&2; exit 2; }
here=$(cd "$(dirname "$0")" && pwd); X=$(cd "$here/../.." && pwd); R=$X/shader/nvvm_graphics
OUT=$1; mkdir -p "$OUT"; OUT=$(cd "$OUT" && pwd)
VK=${NVG_VULKAN_INCLUDE:-$X/vendor-local/Vulkan-Headers/include}
[ -r "$VK/vulkan/vulkan_core.h" ] || { echo "NVGMETAL_BUILD NO_VULKAN_HEADERS: $VK"; exit 2; }
[ -f "$X/build/libair2nvvm.a" ] && [ -f "$X/build/libair2nvvm.link" ] || { echo "NVGMETAL_BUILD NO_AIR2NVVM: run shader/nvvm_graphics/air2nvvm/build_macos.sh first"; exit 2; }
# a stale libair2nvvm.a (older than its sources or its header) read with the new frontal gave "the reflection has no resources" on every pipeline (K1 12-dic)
for f in "$R"/air2nvvm/src/*.cpp "$R"/air2nvvm/src/*.h "$R"/air2nvvm/air2nvvm_api.h; do
  [ ! "$f" -nt "$X/build/libair2nvvm.a" ] || { echo "NVGMETAL_BUILD STALE_AIR2NVVM: $f is newer than build/libair2nvvm.a; run shader/nvvm_graphics/air2nvvm/build_macos.sh again"; exit 2; }
done
[ -f "$X/build/libnvg_vulkan.dylib" ] || echo "note: build/libnvg_vulkan.dylib is missing; the bundle's link will dangle until it is built"
o=$(mktemp -d); trap 'rm -rf "$o"' EXIT
arch=$(uname -m)
# the oldest macOS this bundle runs on: what only macOS 26 has is then a weak reference, and it still loads on 15
minos=15.0; export MACOSX_DEPLOYMENT_TARGET=$minos
inc="-I$X/metal/frontal -I$VK -I$X/include -I$X/metal/core -I$X/metal/shader -I$X/native/inproc -I$R/air2nvvm"
cc="xcrun --sdk macosx clang -arch $arch -mmacosx-version-min=$minos -O2 -g -Wall -Wextra -Werror -Wno-missing-field-initializers"
rm -f "$OUT/objc-warnings.txt"
objs=
. "$X/tools/pjobs.sh"
# every nvg-core source (each package adds its own metal/core/nvg_*.c), the shader compiler, NGI and S3
core=$(cd "$X" && ls metal/core/nvg_*.c)
for f in $core metal/shader/nvg_shader.c metal/shader/nvg_shader_cache.c metal/shader/nvg_shader_recipes.c \
         native/inproc/nvg_ngi.c native/inproc/nvg_s3_pipeline.c native/inproc/nvg_s3_keys.c native/inproc/nvg_s3_keycache.c \
         native/inproc/nvg_s3_twin.c native/inproc/nvg_s3_tess.c native/inproc/nvg_s3_blob.c native/inproc/nvg_s3_compile.c \
         metal/frontal/nvg_frontal.c metal/frontal/nvg_frontal_rt.c metal/frontal/nvg_frontal_mfx.c; do
  ob=$o/$(basename "$f" .c).o; par $cc -std=c11 $inc "-DNVG_DEFAULT_DRIVER_VERSION=\"${NVG_DRIVER_VERSION:-620.85.02}\"" -c "$X/$f" -o "$ob"; objs="$objs $ob"
done
for f in $(cd "$here" && ls NVGMTL*.m); do   # the integrator's files and one per package
  ob=$o/$(basename "$f" .m).o
  # protocol methods NVGMetal does not offer yet are left out on purpose (logged when asked): not an error here
  # ...but a warning that means wrong code (an ivar hidden by self/_cmd, a pointer of another type) is an error
  par sh -c 'w=$1; shift; "$@" 2> "$w"' cc "$o/$(basename "$f" .m).warn" \
    $cc -Wno-error -Werror=shadow-ivar -Werror=incompatible-pointer-types -Werror=int-conversion -Werror=objc-method-access -fobjc-arc -Wno-protocol -Wno-incomplete-implementation -Wno-objc-protocol-method-implementation -Wno-objc-protocol-property-synthesis -Wno-unused-parameter \
    $inc -c "$here/$f" -o "$ob"; objs="$objs $ob"
done
rc=0; par_wait || rc=1
cat "$o"/*.warn >> "$OUT/objc-warnings.txt" 2>/dev/null || true
[ $rc = 0 ] || { grep -h 'error:' "$o"/*.warn | head -20; echo "NVGMETAL_BUILD COMPILE failed"; exit 2; }
B=$OUT/NVGMetal.bundle; rm -rf "$B"
[ -s "$OUT/objc-warnings.txt" ] && echo "note: $(grep -c "warning:" "$OUT/objc-warnings.txt") Objective-C warnings in $OUT/objc-warnings.txt"; mkdir -p "$B/Contents/MacOS" "$B/Contents/Resources"
# the bundle is loaded into every Metal process (sandboxed apps, WindowServer): it may depend only on the system.
# A library the link names outside /usr/lib and /System (MacPorts' libzstd for LLVM) is linked from its static archive.
libs=
for l in $(cat "$X/build/libair2nvvm.link"); do
  case $l in
  /usr/lib/*|/System/*) ;;
  /*.dylib) a=${l%.dylib}.a; [ -f "$a" ] || { echo "NVGMETAL_BUILD NON_SYSTEM_DYLIB: $l has no static archive"; exit 2; }; l=$a ;;
  esac
  libs="$libs $l"
done
xcrun --sdk macosx clang++ -arch $arch -mmacosx-version-min=$minos -bundle $objs "$X/build/libair2nvvm.a" $libs \
  -framework Foundation -framework Metal -framework IOKit -framework IOSurface -framework QuartzCore -o "$B/Contents/MacOS/NVGMetal"
cp "$here/Info.plist" "$B/Contents/Info.plist"
cp -R "$R/air2nvvm/templates" "$B/Contents/Resources/templates"
cp -R "$R/interpose/dp-templates" "$B/Contents/Resources/dp-templates"
# the compute layout's resolved words, once measured on the GPU (metal/frontal/compute-layout: rules.txt + layout.txt)
if [ -f "$here/compute-layout/rules.txt" ]; then cp -R "$here/compute-layout" "$B/Contents/Resources/compute-layout"
else echo "note: no metal/frontal/compute-layout yet: the bundle refuses compute pipelines"; fi
# the graphics layout's resolved words (pb41: rules.txt + the vertex and fragment stages' layout entries)
if [ -f "$here/graphics-layout/rules.txt" ]; then cp -R "$here/graphics-layout" "$B/Contents/Resources/graphics-layout"
else echo "note: no metal/frontal/graphics-layout yet: the bundle refuses render pipelines"; fi
# the same for the tessellation layout (NVG_TESSELLATION=1, pb50/pb51): nvg_frontal_open takes "<dir>-tess" when the device was made with it
for t in compute-layout-tess graphics-layout-tess; do
  [ -f "$here/$t/rules.txt" ] && cp -R "$here/$t" "$B/Contents/Resources/$t"
done
ln -s "$X/build/libnvg_vulkan.dylib" "$B/Contents/MacOS/libnvg_vulkan.dylib"
# NVGVideo's VideoToolbox decoder, registered by NVGMTLVideo.m
sh "$X/metal/video/vtplugin/build_vtplugin.sh" "$o/vt" "$VK" > "$o/vt.log" 2>&1 || { cat "$o/vt.log"; echo "NVGMETAL_BUILD VTPLUGIN failed"; exit 2; }
cp "$o/vt/NVGVideoDecoder.bundle/Contents/MacOS/NVGVideoDecoder" "$B/Contents/MacOS/NVGVideoDecoder"
bad=$(otool -L "$B/Contents/MacOS/NVGMetal" | tail -n +2 | awk '{print $1}' | grep -v -E '^(/usr/lib/|/System/)' || true)
[ -z "$bad" ] || { echo "NVGMETAL_BUILD NON_SYSTEM_DEPENDENCY: $bad"; exit 2; }
codesign -s - --force "$B" > /dev/null 2>&1 || echo "note: ad-hoc signature failed"
# the GPU probes (tools/nvgmetal_*.m, one per package): kernels/shaders of the same name compiled by Apple's Metal
# compiler (CPU), each program against public Metal only; they load the bundle by path, nothing is installed
for m in "$here"/tools/nvgmetal_*.m; do
  n=$(basename "$m" .m)
  if [ -f "$here/tools/$n.metal" ]; then
    xcrun -sdk macosx metal -c "$here/tools/$n.metal" -o "$o/$n.air" && \
      xcrun -sdk macosx metallib "$o/$n.air" -o "$OUT/$n.metallib" || { echo "NVGMETAL_BUILD PROBE_METALLIB $n failed"; exit 2; }
  fi
  # MetalFX only for the probe that uses it: with MetalFX loaded NVGMetal asks for NGX's extensions and does not park the
  # device (nvg_frontal.c ngx_wanted); once DLSS is used the device is not rebuilt after a loss (nvg_frontal_recover)
  fx=; grep -q "MetalFX" "$m" && fx="-framework MetalFX"
  grep -q "MetalPerformanceShadersGraph/" "$m" && fx="$fx -framework MetalPerformanceShaders -framework MetalPerformanceShadersGraph"
  xcrun --sdk macosx clang -arch $arch -mmacosx-version-min=$minos -O1 -g -fobjc-arc -Wall -Wno-deprecated-declarations \
    -I"$X/include" "$m" -framework Foundation -framework Metal -framework IOKit -framework QuartzCore -framework IOSurface -framework AppKit $fx -o "$OUT/$n" \
    2>> "$OUT/objc-warnings.txt" || { echo "NVGMETAL_BUILD PROBE $n failed"; exit 2; }
done
# the bundle also loads on macOS 15, which has no MTL4 classes: a direct reference to one would keep it from loading there
if nm -u "$B/Contents/MacOS/NVGMetal" | grep -E '_OBJC_CLASS_\$_MTL(4|Tensor)'; then echo "NVGMETAL_BUILD MTL4_CLASS_REFERENCE (use NSClassFromString)"; exit 2; fi
und=$(nm -u "$B/Contents/MacOS/NVGMetal" | grep -c '_OBJC_CLASS_\$_MTLIOAccelDevice' || true)
echo "NVGMETAL_BUILD PASS $(shasum -a256 "$B/Contents/MacOS/NVGMetal" | cut -c1-16) $B (MTLIOAccelDevice import: $und)"
