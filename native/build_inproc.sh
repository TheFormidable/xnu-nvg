#!/bin/bash
# Stage 145: build libnvg_vulkan.dylib (in-process ICD facade) next to the bridge runtimes.
set -euo pipefail
cd "$(dirname "$0")"
[[ $(uname -s) == Darwin && $(uname -m) == x86_64 ]] || { echo "Intel macOS required" >&2; exit 2; }
DRIVER_VERSION=${NVG_DRIVER_VERSION:-620.85.02}
case "$DRIVER_VERSION" in 620.70.06|620.85.02) ;; *) echo "unsupported driver version: $DRIVER_VERSION" >&2; exit 2;; esac
DRIVER_DIR=$(printenv NVG_DRIVER_DIR || true)
[ -n "$DRIVER_DIR" ] || DRIVER_DIR="$(cd .. && pwd)/vendor-local/$DRIVER_VERSION"
[ "$(basename "$DRIVER_DIR")" = "$DRIVER_VERSION" ] || { echo "NVG_DRIVER_DIR must end in /$DRIVER_VERSION" >&2; exit 2; }
DRIVER_DIR=$(cd "$DRIVER_DIR" && pwd -P)
export NVG_DRIVER_VERSION="$DRIVER_VERSION"
bash build_abi_runtime.sh
bash build_tls_runtime.sh
cc=(xcrun --sdk macosx clang -arch x86_64)
for lib in libnvg_abi libnvg_tls; do
  install_name_tool -id "@loader_path/$lib.dylib" "../build/$lib.dylib"
done
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -Wno-deprecated-declarations -fvisibility=hidden \
  "-DNVG_DEFAULT_DRIVER_VERSION=\"$DRIVER_VERSION\"" -dynamiclib \
  -install_name @loader_path/libnvg_vulkan.dylib inproc/nvg_loader.c inproc/nvg_icd.c -o ../build/libnvg_vulkan.dylib
# The loader's own SHA-256 (CPU SHA instructions) against CommonCrypto. Host test.
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror inproc/test_nvg_sha256.c -o ../build/test_nvg_sha256
../build/test_nvg_sha256
# Auditoría G5: loader ICD for third-party Vulkan apps (VK_EXT_metal_surface + VK_KHR_swapchain over the facade).
# Installed only by tools/vulkan-apps.sh; nothing else loads it.
"${cc[@]}" -O2 -Wall -Wextra -Werror -Wno-deprecated-declarations -Wno-missing-field-initializers -fno-objc-arc \
  -fvisibility=hidden -dynamiclib -I"${NVG_VULKAN_INCLUDE:-$(cd .. && pwd)/vendor-local/Vulkan-Headers/include}" \
  -install_name @loader_path/libnvg_vkapps.dylib wsi/nvg_vkapps.m -framework Foundation -framework QuartzCore \
  -framework IOSurface -framework CoreVideo -o ../build/libnvg_vkapps.dylib
# NVIDIA's VK_LAYER_NV_present (Smooth Motion) for the Khronos loader; the manifest names the library next to it.
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -fvisibility=hidden "-DNVG_DRIVER=\"$DRIVER_VERSION\"" -dynamiclib \
  -I"${NVG_VULKAN_INCLUDE:-$(cd .. && pwd)/vendor-local/Vulkan-Headers/include}" \
  -install_name @loader_path/libnvg_vkpresent.dylib wsi/nvg_vkpresent.c -o ../build/libnvg_vkpresent.dylib
sed 's|@LIB@|./libnvg_vkpresent.dylib|' wsi/nvg_vkpresent.json > ../build/nvg_vkpresent.json
# Auditoría G5b: the MoltenVK redirect, inserted into every app of the session (libSystem only). Host test first.
cc -std=c11 -Wall -Wextra -Werror wsi/nvg_vkredirect.c wsi/test_vkredirect.c -o ../build/test_vkredirect && ../build/test_vkredirect
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -fvisibility=hidden -dynamiclib -install_name @loader_path/libnvg_vkredirect.dylib \
  wsi/nvg_vkredirect.c -o ../build/libnvg_vkredirect.dylib
codesign -f -s - ../build/libnvg_vkredirect.dylib
# Worktrees do not contain generated ELF inventories. Regenerate from the actual
# pinned vendor files rather than depending on another checkout's reports.
bash prepare_inproc_inventory.sh
(cd .. && python3 inproc_manifest.py \
  --driver-dir "$DRIVER_DIR" \
  --inventory build/inproc-inventory/icd-report.json \
  --extra-inventory build/inproc-inventory/eglcore-report.json \
  --extra-inventory build/inproc-inventory/glvkspirv-report.json \
  --output build/nvg-closure-$DRIVER_VERSION.manifest)
# Stage 149: xnu-nvg's own NVML (libnvidia-ml.so.1 for the guest, link id 37), a host module loaded on the guest's first
# dlopen of that name. nvml_tables.h is generated from the pinned NVIDIA NVML (gen_nvml_tables.py checks its sha256).
NVML_DEFINES=("-DNVG_NVML_DRIVER_VERSION=\"$DRIVER_VERSION\"")
# Both pinned releases (620.70.06, 620.85.02) are audited in gen_nvml_tables.py; their tables are the same data.
if [[ -f "$DRIVER_DIR/libnvidia-ml.so.$DRIVER_VERSION" ]] &&
   python3 nvml/gen_nvml_tables.py "$DRIVER_DIR/libnvidia-ml.so.$DRIVER_VERSION" nvml/nvml_tables.h >/dev/null; then
  :
else
  NVML_DEFINES+=("-DNVG_NVML_UNVERIFIED_TABLES=1")
  echo "NVML_TABLES_SKIP version=$DRIVER_VERSION: architecture/export-table metadata is not audited; those APIs return NOT_SUPPORTED"
fi
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers -fvisibility=hidden "${NVML_DEFINES[@]}" -dynamiclib \
  -install_name @loader_path/libnvg_nvml.dylib nvml/nvg_nvml.c nvml/nvml_rm_backend.c -o ../build/libnvg_nvml.dylib
"${cc[@]}" -std=c11 -O1 -g -Wall -Wextra -Werror -Wno-missing-field-initializers -fsanitize=address,undefined "${NVML_DEFINES[@]}" \
  nvml/nvg_nvml.c nvml/nvml_rm_backend.c nvml/test_nvml.c -o ../build/test_nvml
if [ "$(printenv NVG_BUILD_ONLY || echo 0)" = 1 ]; then
  echo "NVML_TEST SKIPPED: NVG_BUILD_ONLY=1 (compile-only phase)"
else
  ../build/test_nvml 2>/dev/null | tail -1
fi
# Optional modules are manifested only when the exact file is present in this vendor pack.
# This keeps the base Vulkan closure build independent of separately shipped CUDA/NGX/DLSS components.
optional_manifest() {
  local module="$1" stem="$2" output="build/nvg-optional-$2.manifest"
  if [ -r "$DRIVER_DIR/$module" ] && { [ -z "${NVG_VENDOR_LIKE:-}" ] || [ -f "$NVG_VENDOR_LIKE/$module" ]; }; then
    (cd .. && python3 inproc_manifest.py --driver-dir "$DRIVER_DIR" --optional "$module" --output "$output")
  else
    rm -f "../$output" "../$output.json"
    echo "INPROC_OPTIONAL_SKIP $module: not present in $DRIVER_DIR${NVG_VENDOR_LIKE:+ (or not in NVG_VENDOR_LIKE)}"
  fi
}
optional_manifest libcuda.so.$DRIVER_VERSION libcuda
optional_manifest libnvidia-rtcore.so.$DRIVER_VERSION rtcore
optional_manifest libnvidia-present.so.$DRIVER_VERSION nvpresent   # after libcuda: its manifest records libcuda's sha256
optional_manifest libnvidia-ptxjitcompiler.so.$DRIVER_VERSION ptxjit
optional_manifest libnvoptix.so.$DRIVER_VERSION optix
optional_manifest libnvrtc.so.12 nvrtc
optional_manifest libnvrtc-builtins.so.12.9 nvrtcbuiltins
optional_manifest libcudart.so.12 cudart
optional_manifest libcublasLt.so.12 cublaslt
optional_manifest libcublas.so.12 cublas   # CUDA toolkit runtime (not part of the driver pack; see docs/CUDA-UVM.md)
optional_manifest libnvidia-ml.so.$DRIVER_VERSION nvml   # NVIDIA's NVML; without it the runtime's own NVML answers
optional_manifest libnvfatbin.so.12 nvfatbin
optional_manifest libnvJitLink.so.12 nvjitlink
# The driver's video APIs and OpenCL (cuvid before the two that need it)
optional_manifest libnvcuvid.so.$DRIVER_VERSION cuvid
optional_manifest libnvidia-encode.so.$DRIVER_VERSION nvenc
optional_manifest libnvidia-opticalflow.so.$DRIVER_VERSION opticalflow
optional_manifest libnvidia-opencl.so.$DRIVER_VERSION opencl
optional_manifest libOpenCL.so.1.0.0 ocl
optional_manifest libnvidia-api.so.1 nvapi || { rm -f ../build/nvg-optional-nvapi.manifest*; echo 'INPROC_OPTIONAL_SKIP libnvidia-api.so.1: refused (voltage unavailable)'; }   # NvAPI
optional_manifest libnvidia-nvvm.so.$DRIVER_VERSION nvvm
# dependencies first: each dependent manifest records their SHA-256
cupti=libcupti.so.12; [ -r "$DRIVER_DIR/libcupti.so.13" ] && cupti=libcupti.so.13   # tools/cuda-toolkit.sh leaves one of the two
for pair in zlib:libz.so.1 gccs:libgcc_s.so.1 stdcxx:libstdc++.so.6 cufft:libcufft.so.11 cufftw:libcufftw.so.11 curand:libcurand.so.10 \
    cusparse:libcusparse.so.12 cusolver:libcusolver.so.11 cusolvermg:libcusolverMg.so.11 nvjpeg:libnvjpeg.so.12 nppc:libnppc.so.12 \
    nppial:libnppial.so.12 nppicc:libnppicc.so.12 nppidei:libnppidei.so.12 nppif:libnppif.so.12 nppig:libnppig.so.12 nppim:libnppim.so.12 \
    nppist:libnppist.so.12 nppisu:libnppisu.so.12 nppitc:libnppitc.so.12 npps:libnpps.so.12 cudnn:libcudnn.so.9 cudnngraph:libcudnn_graph.so.9 \
    cudnnops:libcudnn_ops.so.9 cudnncnn:libcudnn_cnn.so.9 cudnnadv:libcudnn_adv.so.9 cudnnext:libcudnn_ext.so.9 \
    cudnnprecompiled:libcudnn_engines_precompiled.so.9 cudnnrtc:libcudnn_engines_runtime_compiled.so.9 \
    cudnntensorir:libcudnn_engines_tensor_ir.so.9 cudnnheuristic:libcudnn_heuristic.so.9 \
    cupti:$cupti; do
  optional_manifest "${pair#*:}" "${pair%%:*}"
done
optional_manifest libnvidia-ngx.so.$DRIVER_VERSION ngx
optional_manifest libnvidia-ngx-dlss.so.310.9.16 dlss
optional_manifest libnvg_ngx_probe.so ngxprobe
for pair in dlssd:libnvidia-ngx-dlssd.so.310.9.16 dlssg:libnvidia-ngx-dlssg.so.310.9.16 builtindlssd:libnvidia-ngx-builtin-dlssd.so.310.9.0; do
  stem=${pair%%:*}; file=${pair#*:}
  optional_manifest "$file" "$stem"
done
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers -I"${NVG_VULKAN_INCLUDE:-$(cd .. && pwd)/vendor-local/Vulkan-Headers/include}" inproc/test_inproc_icd.c -o ../build/test_inproc_icd
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers -I"${NVG_VULKAN_INCLUDE:-$(cd .. && pwd)/vendor-local/Vulkan-Headers/include}" inproc/test_icd_preflight.c -o ../build/test_icd_preflight
# Stage 146 physical probe of the optional module (ray queries, VK_NVX_binary_import, capability dump).
python3 inproc/gen_rt_probe_spv.py >/dev/null
# Phase o (OptiX) needs the OptiX SDK headers, which are not kept here (NVIDIA's SDK licence): NVG_OPTIX_INCLUDE, else
# vendor-local/optix-dev/include (git clone --depth 1 --branch v8.0.0 https://github.com/NVIDIA/optix-dev.git). Without
# them the phase reports OPTIX_SKIP.
OPTIX_INC=$(printenv NVG_OPTIX_INCLUDE || true); [ -n "$OPTIX_INC" ] || OPTIX_INC="$(cd .. && pwd)/vendor-local/optix-dev/include"
optix=(); [ -r "$OPTIX_INC/optix_function_table.h" ] && optix=(-DNVG_HAVE_OPTIX -I"$OPTIX_INC" -Iinproc/optix/hostshim)
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers -I"${NVG_VULKAN_INCLUDE:-$(cd .. && pwd)/vendor-local/Vulkan-Headers/include}" -Iinproc ${optix[@]+"${optix[@]}"} inproc/test_rt_probe.c -o ../build/test_rt_probe
# Sparse resources probe for the NVGMetal ASTC/sparse/tile design (2508c38b:docs/historico/diseno/11-astc-sparse-tile.md).
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers -I"${NVG_VULKAN_INCLUDE:-$(cd .. && pwd)/vendor-local/Vulkan-Headers/include}" -I../metal/core inproc/test_sparse_probe.c ../metal/core/nvg_sparse.c ../metal/core/nvg_rules.c -o ../build/test_sparse_probe
nm -gU ../build/libnvg_vulkan.dylib | grep -E 'vk_icd|nvg_backend' 
echo "INPROC_BUILD PASS $(cd ../build && pwd)/libnvg_vulkan.dylib"
