#!/bin/bash
# Build libair2nvvm (and the air2nvvm command) on the Mac, so NVGMetal translates AIR in its own process
# (metal/shader/nvg_shader.c) instead of the cloud: build/libair2nvvm.a, build/air2nvvm, build/air2nvvm_lib_test.
#
# Needs an LLVM 18 or later with its headers and libraries (llvm-config), which Xcode does not ship. Looked for in this
# order: $LLVM_CONFIG, then Homebrew's llvm@20, llvm@19, llvm@18 and llvm (Intel: /usr/local/opt, Apple silicon:
# /opt/homebrew/opt), then MacPorts' llvm-20/19/18 (the Mac's: /opt/local/libexec/llvm-20, LLVM 20.1.8, the cloud's major).
# Nothing is installed by this script: without one it says so and exits 2.
#
# Then, as a check that the Mac's build is the cloud's, it translates the payload's kernel and pb38's object and mesh
# functions and compares the SHA-256 of each GLVC with the cloud's (LLVM 20.1.2: the GLVC holds the bitcode LLVM writes,
# whose identification block names the producer, "LLVM20.1.8" on the Mac; so another LLVM release gives other bytes,
# "differs" is then expected and the NVuc is what to compare). objectMain's
# is pb38's tk-0.glvc, the one that drew on the RTX 5050. The cloud linked the same LLVM libraries statically (Linux,
# LLVM 20.1: no libLLVM at run time) and got the same bytes.
set -euo pipefail
[ "$(uname -s)" != Darwin ] || export MACOSX_DEPLOYMENT_TARGET=${MACOSX_DEPLOYMENT_TARGET:-15.0}   # macOS 15 and 26, whatever Mac builds it
cd "$(dirname "$0")"
X=$(cd ../../.. && pwd); R=$X/shader/nvvm_graphics
[[ $(uname -s) == Darwin ]] || { echo "macOS only (Linux: build.sh)" >&2; exit 2; }
LC=${LLVM_CONFIG:-}
if [ -z "$LC" ]; then
  for p in /usr/local/opt /opt/homebrew/opt; do
    for v in llvm@20 llvm@19 llvm@18 llvm; do [ -x "$p/$v/bin/llvm-config" ] && { LC=$p/$v/bin/llvm-config; break 2; }; done
  done
fi
if [ -z "$LC" ]; then
  for v in 20 19 18; do [ -x /opt/local/libexec/llvm-$v/bin/llvm-config ] && { LC=/opt/local/libexec/llvm-$v/bin/llvm-config; break; }; done
fi
[ -n "$LC" ] || { echo "AIR2NVVM_BUILD NO_LLVM: no llvm-config (LLVM 18+) found; set LLVM_CONFIG or install one (e.g. Homebrew llvm@20)"; exit 2; }
V=$("$LC" --version); M=${V%%.*}
[ "$M" -ge 18 ] || { echo "AIR2NVVM_BUILD OLD_LLVM: $LC is LLVM $V, 18 or later needed"; exit 2; }
mkdir -p "$X/build"; o=$(mktemp -d); trap 'rm -rf "$o"' EXIT
cxx="xcrun --sdk macosx clang++ -arch $(uname -m) -std=c++17 -O1 -g -fexceptions"
# the command and the library, as build.sh, with the Mac's compiler; LLVM linked statically when it has static libraries
for f in src/*.cpp; do
  $cxx $("$LC" --cxxflags) -fexceptions -DAIR2NVVM_NO_MAIN -c "$f" -o "$o/$(basename "$f" .cpp).o" &
  pids="${pids:-} $!"
done
for p in $pids; do wait "$p"; done
rm -f "$X/build/libair2nvvm.a"; ar rcs "$X/build/libair2nvvm.a" "$o"/*.o
# the command's translate.o has main(); the rest of its objects are the library's
$cxx $("$LC" --cxxflags) -fexceptions -c src/translate.cpp -o "$o/main.o"
cmdobjs=$(ls "$o"/*.o | grep -v '/translate\.o$')
if "$LC" --link-static --libs core bitreader bitwriter irreader passes transformutils analysis > /dev/null 2>&1; then
  # a system library the SDK lacks (MacPorts' LLVM wants -lzstd) is linked by its full path from the LLVM's own prefix,
  # never by adding that prefix's lib directory to the search path (it would also put MacPorts' iconv before the SDK's)
  sdk=$(xcrun --sdk macosx --show-sdk-path); pre=$(cd "$("$LC" --prefix)/../.." && pwd); sys=
  for l in $("$LC" --link-static --system-libs); do
    n=${l#-l}
    # a static zstd beside this LLVM (tools/toolchain.sh) is linked in: a package must not need a dylib of the build Mac
    if [ "$n" = zstd ] && [ -f "$("$LC" --prefix)/lib/libzstd.a" ]; then sys="$sys $("$LC" --prefix)/lib/libzstd.a"; continue; fi
    if [ "$n" != "$l" ] && ! ls "$sdk"/usr/lib/lib$n.tbd "$sdk"/usr/lib/lib$n.dylib > /dev/null 2>&1 && [ -f "$pre/lib/lib$n.dylib" ]; then
      l=$pre/lib/lib$n.dylib
    fi
    sys="$sys $l"
  done
  LIBS="$("$LC" --link-static --ldflags) $("$LC" --link-static --libs core bitreader bitwriter irreader passes transformutils analysis ipo)$sys"
  # an LLVM prefix with its own libc++ (tools/toolchain.sh, conda-forge): no -L into it, or the link takes that
  # @rpath/libc++.1.dylib instead of the system's and NVGMetal would not load on another Mac
  if [ -f "$("$LC" --prefix)/lib/libc++.dylib" ]; then
    LIBS="$("$LC" --link-static --libfiles core bitreader bitwriter irreader passes transformutils analysis ipo | tr '\n' ' ')$sys"
  fi
  how=static
else
  LIBS="$("$LC" --ldflags) -lLLVM -Wl,-rpath,$("$LC" --libdir)"; how=shared
fi
$cxx $cmdobjs -o "$X/build/air2nvvm" $LIBS
xcrun --sdk macosx clang -arch $(uname -m) -std=c11 -O1 -Wall -Wextra -Werror -c test_lib.c -o "$o/test_lib.o"
$cxx "$o/test_lib.o" "$X/build/libair2nvvm.a" -o "$X/build/air2nvvm_lib_test" $LIBS
echo "$LIBS" > "$X/build/libair2nvvm.link"   # what a program linking libair2nvvm adds (pb/build_macos.sh with NVG_PB_SHADER=1)
echo "AIR2NVVM_BUILD PASS LLVM $V ($how, $LC) $(shasum -a256 "$X/build/libair2nvvm.a" | cut -c1-16)"
if [ "$(printenv NVG_BUILD_ONLY || echo 0)" = 1 ]; then
  echo "AIR2NVVM_FIXTURES SKIPPED: NVG_BUILD_ONLY=1 (compile-only phase)"
else
  T="--templates $R/air2nvvm/templates --dp-templates $R/interpose/dp-templates --opt 2"
  for c in "core.air:integerOracle:bee230ff1cb70da5:--local-size 64,1,1 --ssbo 0,1" "meshobj.air:objectMain:3d08362608192f93:--local-size 2,1,1" \
           "meshobj.air:meshPayload:0dc7c1697daedc1b:--local-size 4,1,1"; do
    IFS=: read -r f e h a <<< "$c"; d=fixtures/metaltest; [ "$f" = meshobj.air ] && d=fixtures/metal-src
    "$X/build/air2nvvm_lib_test" "$d/$f" "$o/$e" --entry "$e" $a $T
    g=$(shasum -a256 "$o/$e.glvc" | cut -c1-16)
    echo "glvc $e $g $([ "$g" = "$h" ] && echo "= cloud (LLVM 20)" || echo "differs from the cloud's $h (LLVM $V)")"
  done
  # Metal vector function constants: exercise explicit components and scalar splat on real AIR from Apple's compiler.
  xcrun --sdk macosx metal -c fixtures/metal-src/function_constants.metal -o "$o/function_constants.air"
  for c in "v1234:0=1:2:3:4" "v4321:0=4:3:2:1" "splat:0=7"; do
    IFS=: read -r name value <<< "$c"
    "$X/build/air2nvvm" "$o/function_constants.air" --entry vector_constant --fc "$value" --local-size 64,1,1 \
      --templates "$R/air2nvvm/templates" --dp-templates "$R/interpose/dp-templates" --opt 2 \
      -o "$o/$name.bc" --glvc "$o/$name.glvc"
  done
  if cmp -s "$o/v1234.glvc" "$o/v4321.glvc" || cmp -s "$o/v1234.glvc" "$o/splat.glvc" || cmp -s "$o/v4321.glvc" "$o/splat.glvc"; then
    echo "AIR2NVVM_FUNCTION_CONSTANT_VECTOR FAIL: distinct specializations produced identical GLVC" >&2
    exit 1
  fi
  echo "AIR2NVVM_FUNCTION_CONSTANT_VECTOR PASS: component vector, reordered vector and scalar splat produce distinct GLVCs"
fi
