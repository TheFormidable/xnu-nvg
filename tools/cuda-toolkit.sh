#!/bin/bash
# tools/cuda-toolkit.sh [DRIVER_DIR]: fetch NVIDIA's CUDA toolkit runtime libraries (Linux x86-64, CUDA 12.9, the
# redistributable wheels NVIDIA publishes on PyPI) and put them next to the driver's libraries, where the runtime
# loads them as optional modules and native/cuda/build_cuda_dylib.sh builds their .dylib trampolines.
# They are not part of the driver pack and are not kept in this repository. Each download is checked by SHA-256.
#   libcudart.so.12                       the CUDA runtime (3 MB)
#   libnvrtc.so.12, libnvrtc-builtins     run-time compilation of CUDA C++ (90 MB)
#   libcublas.so.12, libcublasLt.so.12    cuBLAS (580 MB; skipped with NVG_TOOLKIT_NO_CUBLAS=1)
set -euo pipefail
D=${1:-$HOME/xnu-nvg/vendor-local/${NVG_DRIVER_VERSION:-620.85.02}}; [ -d "$D" ] || { echo "no existe $D" >&2; exit 2; }
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
P=https://files.pythonhosted.org/packages
get() {  # get URL SHA256 MEMBER...
  local url=$1 sha=$2; shift 2
  local have=1; for m in "$@"; do [ -s "$D/${m##*/}" ] || have=0; done
  [ $have = 1 ] && { echo "ya está: ${*##*/}"; return 0; }
  echo "descargando ${url##*/}"; curl -fL --retry 3 -sS -o "$T/w.whl" "$url"
  [ "$(shasum -a 256 "$T/w.whl" | cut -d' ' -f1)" = "$sha" ] || { echo "SHA-256 distinto: ${url##*/}" >&2; exit 1; }
  unzip -j -o -q "$T/w.whl" "$@" -d "$D"; rm -f "$T/w.whl"
}
get $P/bc/46/a92db19b8309581092a3add7e6fceb4c301a3fd233969856a8cbf042cd3c/nvidia_cuda_runtime_cu12-12.9.79-py3-none-manylinux2014_x86_64.manylinux_2_17_x86_64.whl \
    25bba2dfb01d48a9b59ca474a1ac43c6ebf7011f1b0b8cc44f54eb6ac48a96c3 nvidia/cuda_runtime/lib/libcudart.so.12
get $P/b8/85/e4af82cc9202023862090bfca4ea827d533329e925c758f0cde964cb54b7/nvidia_cuda_nvrtc_cu12-12.9.86-py3-none-manylinux2010_x86_64.manylinux_2_12_x86_64.whl \
    210cf05005a447e29214e9ce50851e83fc5f4358df8b453155d5e1918094dcb4 nvidia/cuda_nvrtc/lib/libnvrtc.so.12 nvidia/cuda_nvrtc/lib/libnvrtc-builtins.so.12.9
[ "${NVG_TOOLKIT_NO_CUBLAS:-0}" = 1 ] || get $P/7b/ea/9b6c36aef90766eebb4763aded157039e797ae9789c9c216e960d1d3cd47/nvidia_cublas_cu12-12.9.3.13-py3-none-manylinux_2_27_x86_64.whl \
    d7d51055f161b317c7105ddaae90e71eda059026074ffef93cf7cde2886bfe72 nvidia/cublas/lib/libcublas.so.12 nvidia/cublas/lib/libcublasLt.so.12
# "sdk" as second argument: what building CUDA programs on this Mac needs besides the libraries above. NVIDIA ships no
# CUDA compiler for macOS; clang compiles CUDA (-x cuda) when it finds a toolkit tree, which native/cuda/build_cuda_sdk.sh
# assembles in $D/../cuda-sdk from these files: the toolkit's headers, libdevice, and NVIDIA's libnvfatbin and
# libnvJitLink (loaded as optional modules, like the rest).
if [ "${2:-}" = sdk ]; then
  S=$(cd "$D/.." && pwd)/cuda-sdk; mkdir -p "$S/include" "$S/nvvm/libdevice"
  hdr() {  # hdr URL SHA256 MARKER [LIB_MEMBER...]: headers of a wheel (and libdevice), plus libraries into $D
    local url=$1 sha=$2 mark=$3; shift 3
    local have=1; [ -s "$S/include/$mark" ] || have=0; for m in "$@"; do [ -s "$D/${m##*/}" ] || have=0; done
    [ $have = 1 ] && { echo "ya está: $mark ${*##*/}"; return 0; }
    echo "descargando ${url##*/}"; curl -fL --retry 3 -sS -o "$T/w.whl" "$url"
    [ "$(shasum -a 256 "$T/w.whl" | cut -d' ' -f1)" = "$sha" ] || { echo "SHA-256 distinto: ${url##*/}" >&2; exit 1; }
    rm -rf "$T/x"; mkdir "$T/x"; unzip -o -q "$T/w.whl" 'nvidia/*' -d "$T/x"; rm -f "$T/w.whl"
    for inc in "$T"/x/nvidia/*/include; do [ -d "$inc" ] && cp -R "$inc/." "$S/include/"; done
    for bc in "$T"/x/nvidia/*/nvvm/libdevice/*.bc; do [ -f "$bc" ] && cp "$bc" "$S/nvvm/libdevice/"; done
    for m in "$@"; do cp "$T/x/$m" "$D/"; done
    rm -rf "$T/x"
  }
  hdr $P/bc/46/a92db19b8309581092a3add7e6fceb4c301a3fd233969856a8cbf042cd3c/nvidia_cuda_runtime_cu12-12.9.79-py3-none-manylinux2014_x86_64.manylinux_2_17_x86_64.whl \
      25bba2dfb01d48a9b59ca474a1ac43c6ebf7011f1b0b8cc44f54eb6ac48a96c3 cuda_runtime.h
  hdr $P/b8/85/e4af82cc9202023862090bfca4ea827d533329e925c758f0cde964cb54b7/nvidia_cuda_nvrtc_cu12-12.9.86-py3-none-manylinux2010_x86_64.manylinux_2_12_x86_64.whl \
      210cf05005a447e29214e9ce50851e83fc5f4358df8b453155d5e1918094dcb4 nvrtc.h
  hdr $P/25/48/b54a06168a2190572a312bfe4ce443687773eb61367ced31e064953dd2f7/nvidia_cuda_nvcc_cu12-12.9.86-py3-none-manylinux2010_x86_64.manylinux_2_12_x86_64.whl \
      5d6a0d32fdc7ea39917c20065614ae93add6f577d840233237ff08e9a38f58f0 crt/host_config.h
  hdr $P/05/9d/1dfeac6c0a33c6a27d5da774c95cd5d7afc772c5502d20165f134bd0c523/nvidia_nvfatbin_cu12-12.9.82-py3-none-manylinux1_x86_64.manylinux_2_5_x86_64.whl \
      16cbfbd12287508212f22f42dff6ff51cf9b528b906f57f615b080da16dea1ea nvFatbin.h nvidia/nvfatbin/lib/libnvfatbin.so.12
  hdr $P/46/0c/c75bbfb967457a0b7670b8ad267bfc4fffdf341c074e0a80db06c24ccfd4/nvidia_nvjitlink_cu12-12.9.86-py3-none-manylinux2010_x86_64.manylinux_2_12_x86_64.whl \
      e3f1171dbdc83c5932a45f0f4c99180a70de9bd2718c1ab77d14104f6d7147f9 nvJitLink.h nvidia/nvjitlink/lib/libnvJitLink.so.12
  # CCCL (nv/target, Thrust, libcu++ headers)
  hdr $P/18/2a/d4cd8506d2044e082f8cd921be57392e6a9b5ccd3ffdf050362430a3d5d5/nvidia_cuda_cccl_cu12-12.9.27-py3-none-manylinux2014_x86_64.manylinux_2_17_x86_64.whl \
      37869e17ce2e1ecec6eddf1927cca0f8c34e64fd848d40453df559091e2d7117 nv/target
  hdr $P/8d/86/2ebe051124f0910422483094101687a06cf162aea1777338a8cc73a4115a/nvidia_nvml_dev_cu12-12.9.79-py3-none-manylinux2014_x86_64.manylinux_2_17_x86_64.whl \
      8bb367913c62cb65be9ae386c58dbf573f1f9e2f01cae54abb87bf5f63c6069e nvml.h
  # cuRAND: only its headers (clang's CUDA wrapper includes curand_mtgp32_kernel.h)
  hdr $P/31/44/193a0e171750ca9f8320626e8a1f2381e4077a65e69e2fb9708bd479e34a/nvidia_curand_cu12-10.3.10.19-py3-none-manylinux_2_27_x86_64.whl \
      49b274db4780d421bd2ccd362e1415c13887c53c214f0d4b761752b8f9f6aa1e curand_mtgp32_kernel.h
  [ "${NVG_TOOLKIT_NO_CUBLAS:-0}" = 1 ] || hdr $P/7b/ea/9b6c36aef90766eebb4763aded157039e797ae9789c9c216e960d1d3cd47/nvidia_cublas_cu12-12.9.3.13-py3-none-manylinux_2_27_x86_64.whl \
      d7d51055f161b317c7105ddaae90e71eda059026074ffef93cf7cde2886bfe72 cublas_v2.h
  echo "CUDA_SDK cabeceras en $S/include ($(ls "$S/include" | wc -l | tr -d ' ') entradas), libdevice: $(ls "$S/nvvm/libdevice")"
fi
ls -l "$D"/libcudart.so.12 "$D"/libnvrtc*.so.12* "$D"/libcublas*.so.12 2>/dev/null
echo "CUDA_TOOLKIT OK en $D"
