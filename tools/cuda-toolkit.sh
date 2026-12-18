#!/bin/bash
# tools/cuda-toolkit.sh [DRIVER_DIR]: fetch NVIDIA's CUDA toolkit runtime libraries (Linux x86-64, CUDA 12.9, the
# redistributable wheels NVIDIA publishes on PyPI) and put them next to the driver's libraries, where the runtime
# loads them as optional modules and native/cuda/build_cuda_dylib.sh builds their .dylib trampolines.
# They are not part of the driver pack and are not kept in this repository. Each download is checked by SHA-256.
#   libcudart.so.12                       the CUDA runtime (3 MB)
#   libnvrtc.so.12, libnvrtc-builtins     run-time compilation of CUDA C++ (90 MB)
#   libcublas.so.12, libcublasLt.so.12    cuBLAS (580 MB; skipped with NVG_TOOLKIT_NO_CUBLAS=1)
set -euo pipefail
D=${1:-$HOME/xnu-nvg/vendor-local/620.70.06}; [ -d "$D" ] || { echo "no existe $D" >&2; exit 2; }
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
ls -l "$D"/libcudart.so.12 "$D"/libnvrtc*.so.12* "$D"/libcublas*.so.12 2>/dev/null
echo "CUDA_TOOLKIT OK en $D"
