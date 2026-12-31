#!/bin/bash
# native/cuda/build_cuda_dylib.sh [OUT]: libcuda.dylib (the CUDA driver API for native programs) and its host test.
# On macOS it builds the Mach-O library; on Linux the same sources as an ELF library, only to run the test.
set -euo pipefail
cd "$(dirname "$0")"; R=$(cd ../.. && pwd); O=${1:-$R/build}; mkdir -p "$O"
DRIVER_VERSION=${NVG_DRIVER_VERSION:-620.85.02}
case "$DRIVER_VERSION" in 620.70.06|620.85.02) ;; *) echo "CUDA_DYLIB unsupported NVIDIA version: $DRIVER_VERSION" >&2; exit 2;; esac
D=$(printenv NVG_DRIVER_DIR || true); [ -n "$D" ] || D=$R/vendor-local/$DRIVER_VERSION
[ "$(basename "$D")" = "$DRIVER_VERSION" ] || { echo "NVG_DRIVER_DIR must end in /$DRIVER_VERSION" >&2; exit 2; }
D=$(cd "$D" && pwd -P)

G=$O/cuda-gen; mkdir -p "$G"
if [ "$(uname -s)" = Darwin ]; then
  cc=(xcrun --sdk macosx clang -arch x86_64); fmt=macho; lib=libcuda.dylib; rt=libnvg_vulkan.dylib
  # with room in the header to give an installed library the path it is installed at (tools/xnvg-cuda instalar)
  room=-Wl,-headerpad_max_install_names
  shared=(-dynamiclib -install_name @rpath/libcuda.dylib -compatibility_version 1 -current_version $DRIVER_VERSION $room)
  rpath=(-Wl,-rpath,@loader_path)
else
  cc=(cc); fmt=elf; lib=libcuda.so; rt=libnvg_vulkan.so; shared=(-shared -fPIC -Wl,-soname,libcuda.so -Wl,-z,defs); rpath=(-Wl,-rpath,'$ORIGIN')
fi
python3 -I gen_cuda_dylib.py "$D/libcuda.so.$DRIVER_VERSION" "$G/nvg_cuda_stubs.S" "$G/nvg_cuda_names.h" $fmt
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -fvisibility=hidden -DNVG_BARE_NAMES -I"$G" "${shared[@]}" nvg_cuda_dylib.c "$G/nvg_cuda_stubs.S" -o "$O/$lib"
# The CUDA toolkit's libraries, when their vendor files are in the driver directory: the same trampolines.
#   toolkit VENDOR_FILE GUEST_SONAME NAME REGEX
# nvg-cuda-libs keeps the name and NVIDIA's major version of each one there is, for tools/tree_lib.sh
echo "cuda 1" > "$O/nvg-cuda-libs"
toolkit() {
  local so=$1 soname=$2 name=$3 rx=$4 g=$O/cuda-gen/$3; [ -r "$D/$so" ] || { echo "CUDA_DYLIB SKIP lib$name: $so is not in $D"; return 0; }
  mkdir -p "$g"; python3 -I gen_cuda_dylib.py "$D/$so" "$g/nvg_cuda_stubs.S" "$g/nvg_cuda_names.h" $fmt "$rx"
  local out=lib$name.dylib sh=(-dynamiclib -install_name "@rpath/lib$name.dylib" ${room:-})
  [ $fmt = macho ] || { out=lib$name.so; sh=(-shared -fPIC -Wl,-soname,lib$name.so -Wl,-z,defs); }
  "${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -fvisibility=hidden $([ "$name" != cudart ] || echo -DNVG_BARE_NAMES) -I"$g" "-DNVG_GUEST_SONAME=\"$soname\"" "-DNVG_DYLIB_NAME=\"lib$name.dylib\"" \
    "${sh[@]}" nvg_cuda_dylib.c "$g/nvg_cuda_stubs.S" -o "$O/$out"
  [ $fmt = macho ] && codesign -f -s - "$O/$out" >/dev/null 2>&1 || true
  echo "$name ${soname##*.so.}" >> "$O/nvg-cuda-libs"
}
toolkit libcudart.so.12 libcudart.so.12 cudart '^(cuda|__cuda)'
toolkit libnvrtc.so.12 libnvrtc.so.12 nvrtc '^nvrtc'
toolkit libcublas.so.12 libcublas.so.12 cublas '^cublas'
toolkit libcublasLt.so.12 libcublasLt.so.12 cublasLt '^cublasLt'
# The rest of the toolkit. cuDNN's engines and libstdc++ have no dylib: the guest libraries load them themselves.
toolkit libcufft.so.11 libcufft.so.11 cufft '^cufft'
toolkit libcufftw.so.11 libcufftw.so.11 cufftw '^fftw'
toolkit libcurand.so.10 libcurand.so.10 curand '^curand'
toolkit libcusparse.so.12 libcusparse.so.12 cusparse '^cusparse'
toolkit libcusolver.so.11 libcusolver.so.11 cusolver '^cusolver'
toolkit libcusolverMg.so.11 libcusolverMg.so.11 cusolverMg '^cusolver'
toolkit libcudnn.so.9 libcudnn.so.9 cudnn '^cudnn'
cupti=libcupti.so.12; [ -r "$D/libcupti.so.13" ] && cupti=libcupti.so.13   # tools/cuda-toolkit.sh leaves one of the two
toolkit $cupti $cupti cupti '^cupti'
toolkit libnvjpeg.so.12 libnvjpeg.so.12 nvjpeg '^nvjpeg'
for n in nppc nppial nppicc nppidei nppif nppig nppim nppist nppisu nppitc npps; do toolkit lib$n.so.12 lib$n.so.12 $n '^npp'; done
toolkit libnvidia-ml.so.$DRIVER_VERSION libnvidia-ml.so.1 nvidia-ml '^nvml'   # NVML (driver pack), for monitoring tools
# NVIDIA's PTX compiler and fat-binary library, behind the two commands a CUDA compiler driver runs (tools/)
toolkit libnvidia-ptxjitcompiler.so.$DRIVER_VERSION libnvidia-ptxjitcompiler.so.1 nvptxcompiler '^nvPTXCompiler'
toolkit libnvfatbin.so.12 libnvfatbin.so.12 nvfatbin '^nvFatbin'
# The driver's video APIs and OpenCL (NVIDIA's ICD loader over NVIDIA's ICD). ffmpeg and others dlopen() the Linux names
# (libcuda.so.1, libnvcuvid.so.1, libnvidia-encode.so.1) on macOS too: links of those names go beside the libraries.
toolkit libnvcuvid.so.$DRIVER_VERSION libnvcuvid.so.1 nvcuvid '^cuvid'
toolkit libnvidia-encode.so.$DRIVER_VERSION libnvidia-encode.so.1 nvidia-encode '^NvEncodeAPI'
toolkit libnvidia-opticalflow.so.$DRIVER_VERSION libnvidia-opticalflow.so.1 nvidia-opticalflow '^NvOF'
toolkit libOpenCL.so.1.0.0 libOpenCL.so.1 OpenCL '^cl[A-Z]'
if [ $fmt = macho ]; then
  for p in nvcuvid nvidia-encode nvidia-opticalflow OpenCL; do [ -r "$O/lib$p.dylib" ] && ln -sfn "lib$p.dylib" "$O/lib$p.so.1"; done
fi
# The driver API and NVML under that name are a library each, with nothing in it but the real one: a program that uses CUDA
# loads them, and then finds them by the bare name (nvg_cuda_dylib.c, bare_names)
echo "" > "$G/empty.c"
for p in cuda nvidia-ml; do
  [ -r "$O/lib$p.${lib##*.}" ] || continue
  rm -f "$O/lib$p.so.1"
  if [ $fmt = macho ]; then
    "${cc[@]}" -dynamiclib -install_name "@rpath/lib$p.so.1" "$G/empty.c" -Wl,-reexport_library,"$O/lib$p.dylib" -Wl,-headerpad_max_install_names -o "$O/lib$p.so.1"
    install_name_tool -change "@rpath/lib$p.dylib" "@loader_path/lib$p.dylib" "$O/lib$p.so.1" 2>/dev/null; codesign -f -s - "$O/lib$p.so.1" 2>/dev/null
  else "${cc[@]}" -shared -fPIC -Wl,-soname,"lib$p.so.1" "$G/empty.c" -L"$O" -Wl,--no-as-needed "-l$p" -Wl,-rpath,'$ORIGIN' -o "$O/lib$p.so.1"; fi
done
# host test: a stand-in runtime in a directory of its own, named like the real one
T=$O/cuda-test; rm -rf "$T"; mkdir -p "$T"
if [ $fmt = macho ]; then "${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -dynamiclib -install_name @rpath/$rt test_cuda_fake_runtime.c -o "$T/$rt"
else "${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -shared -fPIC test_cuda_fake_runtime.c -o "$T/$rt"; fi
cp "$O/$lib" "$T/$lib"
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror test_cuda_dylib.c -L"$T" -lcuda "$T/$rt" "${rpath[@]}" -o "$T/test_cuda_dylib"
NVG_CUDA_RUNTIME="$T/$rt" "$T/test_cuda_dylib"
# reached through a link in another folder, as the system's are (/usr/local/lib): the runtime is next to the library itself
mkdir "$T/system"; ln -s "../$lib" "$T/system/$lib"
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror test_cuda_dylib.c "$T/system/$lib" "$T/$rt" -Wl,-rpath,"$T/system" "${rpath[@]}" -o "$T/test_cuda_link"
"$T/test_cuda_link"
# with no runtime the program's own output stays its own, and the reason is there for who asks for it
NVG_CUDA_RUNTIME="$T/absent" "$T/test_cuda_dylib" absent 2> "$T/err"; [ ! -s "$T/err" ] || { cat "$T/err"; echo "CUDA_DYLIB FAIL: it writes on the program's stderr"; exit 1; }
NVG_STDERR=1 NVG_CUDA_RUNTIME="$T/absent" "$T/test_cuda_dylib" absent 2>&1 >/dev/null | grep -q 'not available.*/absent' || { echo "CUDA_DYLIB FAIL: NVG_STDERR=1 does not say why"; exit 1; }
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror test_cuda_absent.c $([ $fmt = macho ] || echo -ldl) -o "$T/test_cuda_absent"
NVG_CUDA_RUNTIME="$T/absent" "$T/test_cuda_absent" "$O" ".${lib##*.}"
# NVIDIA's driver libraries by their bare Linux name, in a program that links only the runtime library, or only the driver's
for l in cuda:cuInit cudart:cudaGetDeviceCount; do
  [ -r "$O/lib${l%:*}.${lib##*.}" ] || continue
  "${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror "-DLINKED=${l#*:}" test_cuda_names.c -L"$O" "-l${l%:*}" "-Wl,-rpath,$O" $([ $fmt = macho ] || echo -ldl) -o "$T/names-${l%:*}"
  "$T/names-${l%:*}" libcuda.so.1 cuInit cuGetErrorString
  [ ! -r "$O/libnvidia-ml.${lib##*.}" ] || "$T/names-${l%:*}" libnvidia-ml.so.1 nvmlInit_v2 nvmlErrorString
done
# the tree's programs: the CUDA compiler driver (bin/nvg-cuda-clang++, bin/nvcc) and what it hands to clang, and the small ones
for p in cuda_driver ptxas fatbin_segment nvidia_smi; do bash tools/test_$p.sh; done
# the GPU check (run by hand or by tools/tanda with Isaac's OK): a native program that only links libcuda.dylib
[ $fmt = macho ] && "${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -I../inproc cuda_dylib_gpu.c -L"$O" -lcuda "${rpath[@]}" -o "$O/cuda_dylib_gpu"
[ $fmt = macho ] && "${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -I../inproc cuda_dylib_ipc.c -L"$O" -lcuda "${rpath[@]}" -o "$O/cuda_dylib_ipc"
# what CUDA does when a process is killed, a kernel faults or unified memory storms: run by hand, by Isaac, with
# tools/pruebas/cuda-fallos.sh (host test: native/tests/test_cuda_fault.sh)
[ $fmt = macho ] && "${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror cuda_dylib_fault.c -L"$O" -lcuda "${rpath[@]}" -o "$O/cuda_dylib_fault"
# device memory from one process to the next (host test: native/tests/test_cuda_scrub.sh). It holds over half of the
# card twice for a few seconds: run by hand, with the card's lock, and not by tools/tanda
[ $fmt = macho ] && "${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror cuda_dylib_scrub.c -L"$O" -lcuda "${rpath[@]}" -o "$O/cuda_dylib_scrub"
[ $fmt = macho ] && [ -r "$O/libnvrtc.dylib" ] && "${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror nvrtc_dylib_gpu.c -L"$O" -lnvrtc -lcuda "${rpath[@]}" -o "$O/nvrtc_dylib_gpu"
[ $fmt = macho ] && [ -r "$O/libcudart.dylib" ] && "${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror cudart_dylib_gpu.c -L"$O" -lcudart "${rpath[@]}" -o "$O/cudart_dylib_gpu"
[ $fmt = macho ] && [ -r "$O/libcublas.dylib" ] && [ -r "$O/libcudart.dylib" ] && "${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror cublas_dylib_gpu.c -L"$O" -lcublas -lcudart "${rpath[@]}" -o "$O/cublas_dylib_gpu"
I=$(cd "$D/.." && pwd)/cuda-sdk/include
# API areas with no other GPU test (structures from NVIDIA's cuda.h); run by hand too, until it has passed once
[ $fmt = macho ] && [ -r "$I/cuda.h" ] && "${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -isystem "$I" cuda_dylib_paridad.c -L"$O" -lcuda "${rpath[@]}" -o "$O/cuda_dylib_paridad"
if [ $fmt = macho ] && [ -r "$I/cudnn.h" ] && [ -r "$I/cupti.h" ] && [ -r "$O/libcupti.dylib" ] && [ -r "$I/cufft.h" ] && [ -r "$I/cuda_runtime.h" ] && [ -r "$O/libcudnn.dylib" ] && [ -r "$O/libcudart.dylib" ]; then
  "${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -isystem "$I" cuda_libs_gpu.c -L"$O" -lcurand -lcufft -lcusparse -lcusolver -lnppc -lnpps -lnvjpeg -lcudnn -lcupti -lcudart -lcuda "${rpath[@]}" -o "$O/cuda_libs_gpu"
fi
[ $fmt = macho ] && [ -r "$O/libnvidia-ml.dylib" ] && "${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror nvml_dylib_gpu.c -L"$O" -lnvidia-ml "${rpath[@]}" -o "$O/nvml_dylib_gpu"
[ $fmt = macho ] && [ -r "$O/libnvidia-ml.dylib" ] && "${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror nvml_vram.c -L"$O" -lnvidia-ml "${rpath[@]}" -o "$O/nvml_vram"
[ $fmt = macho ] && codesign -f -s - "$O/$lib" >/dev/null 2>&1 || true
# The CUDA toolkit tree for building CUDA programs on this Mac (headers and libdevice come from
# tools/cuda-toolkit.sh DIR sdk): clang -x cuda --cuda-path=$S finds include/, nvvm/libdevice, bin/ptxas, bin/fatbinary
# and version.json there; lib/ holds the .dylib a program links. NVG_CUDA_CLANG names the clang++ to test with
# (one with the NVPTX target; Apple's has none), else Homebrew's llvm.
S=$(cd "$D/.." && pwd)/cuda-sdk
if [ $fmt = macho ] && [ -r "$S/include/cuda_runtime.h" ] && [ -r "$O/libnvfatbin.dylib" ] && [ -r "$O/libnvptxcompiler.dylib" ] && [ -r "$O/libcudart.dylib" ]; then
  mkdir -p "$S/bin"; bash tools/tree_lib.sh "$O" "$S"
  program() { "${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror "tools/$1" "${@:3}" -L"$O" -Wl,-rpath,"$O" -o "$S/bin/$2"; }
  program nvg_ptxas.c ptxas -lnvptxcompiler
  program nvg_fatbinary.c fatbinary -lnvfatbin
  program nvg_fatbin_segment.c nvg-fatbin-segment
  program nvcc_device_query.c __nvcc_device_query -lcuda
  [ ! -r "$O/libnvidia-ml.dylib" ] || program nvidia_smi.c nvidia-smi -lnvidia-ml
  printf '{\n  "cuda" : { "name" : "CUDA SDK", "version" : "12.9.79" }\n}\n' > "$S/version.json"
  echo "CUDA Version 12.9.79" > "$S/version.txt"
  mkdir -p "$S/nvg-compat"; cp compat/math.h compat/nvg_cuda_clang_fix.h "$S/nvg-compat/"   # see the header
  cp compat/nvg_cupti_cuda12.h "$S/include/"   # for programs that use CUPTI: see the header
  # the CUDA compiler of the tree (clang with what it needs here), nvcc's name for it, and the CMake toolchain file
  # that makes a CMake project use them: what tools/xnvg-cuda runs
  cp tools/nvcc tools/nvg-cuda-clang++ "$S/bin/"; chmod +x "$S/bin/nvcc" "$S/bin/nvg-cuda-clang++"; cp tools/toolchain.cmake "$S/"
  # Archives with one empty object, for what build systems name on the link line and holds nothing here: libcudadevrt is
  # device code (dynamic parallelism) that nvcc links into the device image; the others go with NVIDIA's static libraries
  # (tree_lib.sh), and rt is a Linux one that CMake adds with them.
  "${cc[@]}" -c "$O/cuda-gen/empty.c" -o "$O/cuda-gen/empty.o"
  for a in cudadevrt culibos cusolver_lapack_static cusolver_metis_static metis_static nvrtc-builtins_static rt; do
    rm -f "$S/lib/lib$a.a"; ar rcs "$S/lib/lib$a.a" "$O/cuda-gen/empty.o" 2>/dev/null
  done
  K=$(printenv NVG_CUDA_CLANG || true)
  [ -n "$K" ] || for k in /usr/local/opt/llvm/bin/clang++ /opt/homebrew/opt/llvm/bin/clang++; do [ -x "$k" ] && { K=$k; break; }; done
  if [ -n "$K" ] && "$K" --print-targets 2>/dev/null | grep -q nvptx64; then
    sdk=$(xcrun --sdk macosx --show-sdk-path)
    # --no-offload-new-driver, as the tree's compiler passes it (tools/nvg-cuda-clang++): without it clang 20 and later
    # pack no PTX, and these two would hold sm_90 code alone, which no newer card runs
    "$K" -x cuda --cuda-path="$S" --cuda-gpu-arch=sm_90 --no-offload-new-driver -Wno-unknown-cuda-version -D_ALLOW_UNSUPPORTED_LIBCPP -Xclang -target-sdk-version=12.5 -std=c++17 -O2 -arch x86_64 -isysroot "$sdk" sdk_axpy_gpu.cu \
      -L"$O" -lcudart -Wl,-rpath,"$O" -o "$O/sdk_axpy_gpu" && echo "CUDA_SDK BUILD PASS $S ($("$K" --version | head -1))"
    "$K" -x cuda --cuda-path="$S" --cuda-gpu-arch=sm_90 --no-offload-new-driver -Wno-unknown-cuda-version -D_ALLOW_UNSUPPORTED_LIBCPP -Xclang -target-sdk-version=12.5 -std=c++17 -O3 -arch x86_64 -isysroot "$sdk" -include "$S/nvg-compat/nvg_cuda_clang_fix.h" sdk_feat_gpu.cu \
      -L"$O" -lcudart -Wl,-rpath,"$O" -o "$O/sdk_feat_gpu" && echo "CUDA_SDK BUILD PASS sdk_feat_gpu"
  else echo "CUDA_SDK SKIP compile test: no clang with the NVPTX target (brew install llvm, or NVG_CUDA_CLANG)"; fi
else [ $fmt = macho ] && echo "CUDA_SDK SKIP: $S/include or the nvfatbin/nvptxcompiler/cudart dylibs are missing (tools/cuda-toolkit.sh DIR sdk)"; fi
echo "CUDA_DYLIB BUILD PASS $O/$lib"
