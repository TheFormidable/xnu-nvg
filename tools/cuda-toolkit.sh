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
SDK=0; [ "${2:-}" = sdk ] && SDK=1
# Which CUPTI. 13.0.85: on the RTX 5050 (chip GB207) it hands over its records (run on the card, docs/CUDA-UVM.md); it
# is the newest release whose imports are the ones 12.9.79 has. 12.9.79, the last of the CUDA 12 line, does not name
# that chip and answers CUPTI_ERROR_INVALID_DEVICE there (as an older CUPTI does on Linux with a chip it does not name);
# NVG_TOOLKIT_CUPTI=12 fetches it instead, for a card it names. The tree holds one of the two, library and headers. The
# headers of 13.0.85 describe CUDA 13: a program includes <nvg_cupti_cuda12.h> in place of <cupti.h>.
#   cupti=(URL SHA256 LIBRARY CUPTI_API_VERSION)
case "${NVG_TOOLKIT_CUPTI:-13}" in
  12) cupti=($P/c1/2e/b84e32197e33f39907b455b83395a017e697c07a449a2b15fd07fc1c9981/nvidia_cuda_cupti_cu12-12.9.79-py3-none-manylinux_2_25_x86_64.whl
             096bcf334f13e1984ba36685ad4c1d6347db214de03dbb6eebb237b41d9d934f nvidia/cuda_cupti/lib/libcupti.so.12 28); cupti_other=libcupti.so.13;;
  13) cupti=($P/33/6d/737d164b4837a9bbd202f5ae3078975f0525a55730fe871d8ed4e3b952b0/nvidia_cuda_cupti-13.0.85-py3-none-manylinux_2_25_x86_64.whl
             4eb01c08e859bf924d222250d2e8f8b8ff6d3db4721288cf35d14252a4d933c8 nvidia/cu13/lib/libcupti.so.13 130001); cupti_other=libcupti.so.12;;
  *) echo "NVG_TOOLKIT_CUPTI: 12 (CUPTI 12.9.79) o 13 (CUPTI 13.0.85), no '$NVG_TOOLKIT_CUPTI'" >&2; exit 2;;
esac
# baja URL FILE: one download. A connection that drops halfway ("curl: (56) Recv failure") is not among the failures
# that curl's own --retry tries again, so the download is repeated here, and it is named when it gives up
baja() {
  local i=1
  echo "descargando ${1##*/}"
  until curl -fL --retry 3 -sS -o "$2" "$1"; do
    [ $i -lt 4 ] || { echo "no se pudo descargar ${1##*/} tras $i intentos" >&2; exit 1; }
    echo "la descarga de ${1##*/} falló (intento $i de 4); se repite en $((i * 5)) s" >&2
    sleep $((i * 5)); i=$((i + 1))
  done
}
whl() {  # whl URL SHA256: leaves the checked wheel in $T/SHA256.whl; with "sdk" one download serves get and hdr
  [ -s "$T/$2.whl" ] && return 0
  baja "$1" "$T/part.whl"
  [ "$(shasum -a 256 "$T/part.whl" | cut -d' ' -f1)" = "$2" ] || { echo "SHA-256 distinto: ${1##*/}" >&2; exit 1; }
  mv "$T/part.whl" "$T/$2.whl"
}
get() {  # get URL SHA256 MEMBER...
  local url=$1 sha=$2; shift 2
  local have=1; for m in "$@"; do [ -s "$D/${m##*/}" ] || have=0; done
  [ $have = 1 ] && { echo "ya está: ${*##*/}"; return 0; }
  whl "$url" "$sha"
  unzip -j -o -q "$T/$sha.whl" "$@" -d "$D"; [ $SDK = 1 ] || rm -f "$T/$sha.whl"
}
conda() {  # conda URL SHA256 MEMBER: one library of a .tar.bz2 package
  [ -s "$D/${3##*/}" ] && { echo "ya está: ${3##*/}"; return 0; }
  baja "$1" "$T/p.tar.bz2"
  [ "$(shasum -a 256 "$T/p.tar.bz2" | cut -d' ' -f1)" = "$2" ] || { echo "SHA-256 distinto: ${1##*/}" >&2; exit 1; }
  rm -rf "$T/c"; mkdir "$T/c"; tar -xjf "$T/p.tar.bz2" -C "$T/c"; cp -L "$T/c/$3" "$D/${3##*/}"; rm -rf "$T/c" "$T/p.tar.bz2"
}
gccrt() {   # GNU libstdc++ and libgcc_s (not NVIDIA's): NvAPI (GPU voltage in NVMetrics) needs them too
  conda https://conda.anaconda.org/conda-forge/linux-64/libstdcxx-ng-12.2.0-h46fd767_19.tar.bz2 \
      0289e6a7b9a5249161a3967909e12dcfb4ab4475cdede984635d3fb65c606f08 lib/libstdc++.so.6
  conda https://conda.anaconda.org/conda-forge/linux-64/libgcc-ng-12.2.0-h65d4601_19.tar.bz2 \
      f3899c26824cee023f1e360bd0859b0e149e2b3e8b1668bc6dd04bfc70dcd659 lib/libgcc_s.so.1
}
if [ "${2:-}" = gccrt ]; then gccrt; exit 0; fi   # build and install: only these two
get $P/bc/46/a92db19b8309581092a3add7e6fceb4c301a3fd233969856a8cbf042cd3c/nvidia_cuda_runtime_cu12-12.9.79-py3-none-manylinux2014_x86_64.manylinux_2_17_x86_64.whl \
    25bba2dfb01d48a9b59ca474a1ac43c6ebf7011f1b0b8cc44f54eb6ac48a96c3 nvidia/cuda_runtime/lib/libcudart.so.12
get $P/b8/85/e4af82cc9202023862090bfca4ea827d533329e925c758f0cde964cb54b7/nvidia_cuda_nvrtc_cu12-12.9.86-py3-none-manylinux2010_x86_64.manylinux_2_12_x86_64.whl \
    210cf05005a447e29214e9ce50851e83fc5f4358df8b453155d5e1918094dcb4 nvidia/cuda_nvrtc/lib/libnvrtc.so.12 nvidia/cuda_nvrtc/lib/libnvrtc-builtins.so.12.9
[ "${NVG_TOOLKIT_NO_CUBLAS:-0}" = 1 ] || get $P/7b/ea/9b6c36aef90766eebb4763aded157039e797ae9789c9c216e960d1d3cd47/nvidia_cublas_cu12-12.9.3.13-py3-none-manylinux_2_27_x86_64.whl \
    d7d51055f161b317c7105ddaae90e71eda059026074ffef93cf7cde2886bfe72 nvidia/cublas/lib/libcublas.so.12 nvidia/cublas/lib/libcublasLt.so.12
# The rest of the toolkit: cuFFT, cuRAND, cuSPARSE, cuSOLVER, NPP, nvJPEG and cuDNN 9 (about 2 GB of downloads; skipped
# with NVG_TOOLKIT_NO_EXTRAS=1), and what they are linked against that is not NVIDIA's: GNU libstdc++ and libgcc_s
# and zlib, as conda-forge builds them for glibc 2.17.
if [ "${NVG_TOOLKIT_NO_EXTRAS:-0}" != 1 ]; then
  gccrt
  conda https://conda.anaconda.org/conda-forge/linux-64/libzlib-1.2.13-h166bdaf_4.tar.bz2 \
      22f3663bcf294d349327e60e464a51cd59664a71b8ed70c28a9f512d10bc77dd lib/libz.so.1
  get $P/95/f4/61e6996dd20481ee834f57a8e9dca28b1869366a135e0d42e2aa8493bdd4/nvidia_cufft_cu12-11.4.1.4-py3-none-manylinux2014_x86_64.manylinux_2_17_x86_64.whl \
      c67884f2a7d276b4b80eb56a79322a95df592ae5e765cf1243693365ccab4e28 \
      nvidia/cufft/lib/libcufft.so.11 nvidia/cufft/lib/libcufftw.so.11
  get $P/31/44/193a0e171750ca9f8320626e8a1f2381e4077a65e69e2fb9708bd479e34a/nvidia_curand_cu12-10.3.10.19-py3-none-manylinux_2_27_x86_64.whl \
      49b274db4780d421bd2ccd362e1415c13887c53c214f0d4b761752b8f9f6aa1e \
      nvidia/curand/lib/libcurand.so.10
  get $P/33/40/79b0c64d44d6c166c0964ec1d803d067f4a145cca23e23925fd351d0e642/nvidia_cusolver_cu12-11.7.5.82-py3-none-manylinux_2_27_x86_64.whl \
      15da72d1340d29b5b3cf3fd100e3cd53421dde36002eda6ed93811af63c40d88 \
      nvidia/cusolver/lib/libcusolver.so.11 nvidia/cusolver/lib/libcusolverMg.so.11
  get $P/12/46/b0fd4b04f86577921feb97d8e2cf028afe04f614d17fb5013de9282c9216/nvidia_cusparse_cu12-12.5.10.65-py3-none-manylinux2014_x86_64.manylinux_2_17_x86_64.whl \
      73060ce019ac064a057267c585bf1fd5a353734151f87472ff02b2c5c9984e78 \
      nvidia/cusparse/lib/libcusparse.so.12
  get $P/a6/8e/efdf6ffa8a63e0bc8c90d1fcbf0cd5d0e8fcc52e68de12fc79c36b587f0e/nvidia_npp_cu12-12.4.1.87-py3-none-manylinux_2_27_x86_64.whl \
      a586435420f08a804ebe83c09f2757d53fdee65364f2129e36d7476ab66c6197 \
      nvidia/npp/lib/libnppc.so.12 nvidia/npp/lib/libnppial.so.12 nvidia/npp/lib/libnppicc.so.12 nvidia/npp/lib/libnppidei.so.12 nvidia/npp/lib/libnppif.so.12 nvidia/npp/lib/libnppig.so.12 nvidia/npp/lib/libnppim.so.12 nvidia/npp/lib/libnppist.so.12 nvidia/npp/lib/libnppisu.so.12 nvidia/npp/lib/libnppitc.so.12 nvidia/npp/lib/libnpps.so.12
  get $P/57/68/d3526394584134a23f2500833c62d3352e1feda7547041f4612b1a183aa3/nvidia_nvjpeg_cu12-12.4.0.76-py3-none-manylinux2014_x86_64.manylinux_2_17_x86_64.whl \
      3888f10b32fbd58e80166c48e01073732d752fa5f167b7cb5b9615f1c6375a20 \
      nvidia/nvjpeg/lib/libnvjpeg.so.12
  rm -f "$D/$cupti_other"; get "${cupti[0]}" "${cupti[1]}" "${cupti[2]}"
  get $P/b0/d4/61e0dbc4673928440c8be78293ae2eb8c485889d29e71b09cc3041934c59/nvidia_cudnn_cu12-9.29.0.40-py3-none-manylinux_2_27_x86_64.whl \
      d9b9184290e7f9997bcd7ccaef4e992f7f736e0717755bbd6002afac611e97aa \
      nvidia/cudnn/lib/libcudnn.so.9 nvidia/cudnn/lib/libcudnn_adv.so.9 nvidia/cudnn/lib/libcudnn_cnn.so.9 nvidia/cudnn/lib/libcudnn_engines_precompiled.so.9 nvidia/cudnn/lib/libcudnn_engines_runtime_compiled.so.9 nvidia/cudnn/lib/libcudnn_engines_tensor_ir.so.9 nvidia/cudnn/lib/libcudnn_ext.so.9 nvidia/cudnn/lib/libcudnn_graph.so.9 nvidia/cudnn/lib/libcudnn_heuristic.so.9 nvidia/cudnn/lib/libcudnn_ops.so.9
fi
# "sdk" as second argument: what building CUDA programs on this Mac needs besides the libraries above. NVIDIA ships no
# CUDA compiler for macOS; clang compiles CUDA (-x cuda) when it finds a toolkit tree, which native/cuda/build_cuda_sdk.sh
# assembles in $D/../cuda-sdk from these files: the toolkit's headers, libdevice, and NVIDIA's libnvfatbin and
# libnvJitLink (loaded as optional modules, like the rest).
if [ $SDK = 1 ]; then
  S=$(cd "$D/.." && pwd)/cuda-sdk; mkdir -p "$S/include" "$S/nvvm/libdevice"
  hdr() {  # hdr URL SHA256 MARKER [LIB_MEMBER...]: headers of a wheel (and libdevice), plus libraries into $D
    local url=$1 sha=$2 mark=$3; shift 3
    local have=1; [ -s "$S/include/$mark" ] || have=0; for m in "$@"; do [ -s "$D/${m##*/}" ] || have=0; done
    [ $have = 1 ] && { echo "ya está: $mark ${*##*/}"; rm -f "$T/$sha.whl"; return 0; }
    whl "$url" "$sha"
    rm -rf "$T/x"; mkdir "$T/x"; unzip -o -q "$T/$sha.whl" 'nvidia/*' -d "$T/x"; rm -f "$T/$sha.whl"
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
  # NVTX: only its headers, which are the whole of it (with no tool listening, its calls do nothing)
  hdr $P/86/ed/bb230dce7741f2778ba2ae3e8778fdb8bc58eee9fd95f07bf7b2d18e8081/nvidia_nvtx_cu12-12.9.79-py3-none-manylinux1_x86_64.manylinux_2_5_x86_64.whl \
      fec150986817f2b4e7eed72ed059f2dcb9ba3856b9a96134e448eac946a6952f nvtx3/nvToolsExt.h
  [ "${NVG_TOOLKIT_NO_CUBLAS:-0}" = 1 ] || hdr $P/7b/ea/9b6c36aef90766eebb4763aded157039e797ae9789c9c216e960d1d3cd47/nvidia_cublas_cu12-12.9.3.13-py3-none-manylinux_2_27_x86_64.whl \
      d7d51055f161b317c7105ddaae90e71eda059026074ffef93cf7cde2886bfe72 cublas_v2.h
  if [ "${NVG_TOOLKIT_NO_EXTRAS:-0}" != 1 ]; then
    hdr $P/95/f4/61e6996dd20481ee834f57a8e9dca28b1869366a135e0d42e2aa8493bdd4/nvidia_cufft_cu12-11.4.1.4-py3-none-manylinux2014_x86_64.manylinux_2_17_x86_64.whl \
        c67884f2a7d276b4b80eb56a79322a95df592ae5e765cf1243693365ccab4e28 cufft.h
    hdr $P/12/46/b0fd4b04f86577921feb97d8e2cf028afe04f614d17fb5013de9282c9216/nvidia_cusparse_cu12-12.5.10.65-py3-none-manylinux2014_x86_64.manylinux_2_17_x86_64.whl \
        73060ce019ac064a057267c585bf1fd5a353734151f87472ff02b2c5c9984e78 cusparse.h
    hdr $P/33/40/79b0c64d44d6c166c0964ec1d803d067f4a145cca23e23925fd351d0e642/nvidia_cusolver_cu12-11.7.5.82-py3-none-manylinux_2_27_x86_64.whl \
        15da72d1340d29b5b3cf3fd100e3cd53421dde36002eda6ed93811af63c40d88 cusolverDn.h
    hdr $P/a6/8e/efdf6ffa8a63e0bc8c90d1fcbf0cd5d0e8fcc52e68de12fc79c36b587f0e/nvidia_npp_cu12-12.4.1.87-py3-none-manylinux_2_27_x86_64.whl \
        a586435420f08a804ebe83c09f2757d53fdee65364f2129e36d7476ab66c6197 npp.h
    hdr $P/57/68/d3526394584134a23f2500833c62d3352e1feda7547041f4612b1a183aa3/nvidia_nvjpeg_cu12-12.4.0.76-py3-none-manylinux2014_x86_64.manylinux_2_17_x86_64.whl \
        3888f10b32fbd58e80166c48e01073732d752fa5f167b7cb5b9615f1c6375a20 nvjpeg.h
    hdr $P/b0/d4/61e0dbc4673928440c8be78293ae2eb8c485889d29e71b09cc3041934c59/nvidia_cudnn_cu12-9.29.0.40-py3-none-manylinux_2_27_x86_64.whl \
        d9b9184290e7f9997bcd7ccaef4e992f7f736e0717755bbd6002afac611e97aa cudnn.h
    # the headers of the other release are fetched again: a program compiled with them would read this one's records wrong
    grep -qs "define CUPTI_API_VERSION ${cupti[3]}\$" "$S/include/cupti_version.h" || rm -f "$S/include/cupti.h"
    hdr "${cupti[0]}" "${cupti[1]}" cupti.h
  fi
  echo "CUDA_SDK cabeceras en $S/include ($(ls "$S/include" | wc -l | tr -d ' ') entradas), libdevice: $(ls "$S/nvvm/libdevice")"
fi
ls -l "$D"/libcudart.so.12 "$D"/libnvrtc*.so.12* "$D"/libcublas*.so.12 2>/dev/null || true   # sin cuBLAS no es un fallo
echo "CUDA_TOOLKIT OK en $D"
