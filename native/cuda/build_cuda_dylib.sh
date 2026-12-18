#!/bin/bash
# native/cuda/build_cuda_dylib.sh [OUT]: libcuda.dylib (the CUDA driver API for native programs) and its host test.
# On macOS it builds the Mach-O library; on Linux the same sources as an ELF library, only to run the test.
set -euo pipefail
cd "$(dirname "$0")"; R=$(cd ../.. && pwd); O=${1:-$R/build}; mkdir -p "$O"
D=$(printenv NVG_DRIVER_DIR || true); [ -n "$D" ] || D=$R/vendor-local/620.70.06
G=$O/cuda-gen; mkdir -p "$G"
if [ "$(uname -s)" = Darwin ]; then
  cc=(xcrun --sdk macosx clang -arch x86_64); fmt=macho; lib=libcuda.dylib; rt=libnvg_vulkan.dylib
  shared=(-dynamiclib -install_name @rpath/libcuda.dylib -compatibility_version 1 -current_version 620.70.6)
  rpath=(-Wl,-rpath,@loader_path)
else
  cc=(cc); fmt=elf; lib=libcuda.so; rt=libnvg_vulkan.so; shared=(-shared -fPIC -Wl,-soname,libcuda.so -Wl,-z,defs); rpath=(-Wl,-rpath,'$ORIGIN')
fi
python3 -I gen_cuda_dylib.py "$D/libcuda.so.620.70.06" "$G/nvg_cuda_stubs.S" "$G/nvg_cuda_names.h" $fmt
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -fvisibility=hidden -I"$G" "${shared[@]}" nvg_cuda_dylib.c "$G/nvg_cuda_stubs.S" -o "$O/$lib"
# host test: a stand-in runtime in a directory of its own, named like the real one
T=$O/cuda-test; rm -rf "$T"; mkdir -p "$T"
if [ $fmt = macho ]; then "${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -dynamiclib -install_name @rpath/$rt test_cuda_fake_runtime.c -o "$T/$rt"
else "${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -shared -fPIC test_cuda_fake_runtime.c -o "$T/$rt"; fi
cp "$O/$lib" "$T/$lib"
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror test_cuda_dylib.c -L"$T" -lcuda "$T/$rt" "${rpath[@]}" -o "$T/test_cuda_dylib"
NVG_CUDA_RUNTIME="$T/$rt" "$T/test_cuda_dylib"
NVG_CUDA_RUNTIME="$T/absent" "$T/test_cuda_dylib" absent 2>/dev/null
# the GPU check (run by hand or by tools/tanda with Isaac's OK): a native program that only links libcuda.dylib
[ $fmt = macho ] && "${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -I../inproc cuda_dylib_gpu.c -L"$O" -lcuda "${rpath[@]}" -o "$O/cuda_dylib_gpu"
[ $fmt = macho ] && "${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -I../inproc cuda_dylib_ipc.c -L"$O" -lcuda "${rpath[@]}" -o "$O/cuda_dylib_ipc"
[ $fmt = macho ] && codesign -f -s - "$O/$lib" >/dev/null 2>&1 || true
echo "CUDA_DYLIB BUILD PASS $O/$lib"
