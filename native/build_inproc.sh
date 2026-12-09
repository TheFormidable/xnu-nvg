#!/bin/bash
# Stage 145: build libnvg_vulkan.dylib (in-process ICD facade) next to the bridge runtimes.
set -euo pipefail
cd "$(dirname "$0")"
[[ $(uname -s) == Darwin && $(uname -m) == x86_64 ]] || { echo "Intel macOS required" >&2; exit 2; }
DRIVER_DIR=$(printenv NVG_DRIVER_DIR || true)
[ -n "$DRIVER_DIR" ] || DRIVER_DIR="$(cd .. && pwd)/vendor-local/620.70.06"
DRIVER_DIR=$(cd "$DRIVER_DIR" && pwd -P)
bash build_abi_runtime.sh
bash build_tls_runtime.sh
cc=(xcrun --sdk macosx clang -arch x86_64)
for lib in libnvg_abi libnvg_tls; do
  install_name_tool -id "@loader_path/$lib.dylib" "../build/$lib.dylib"
done
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -Wno-deprecated-declarations -fvisibility=hidden -dynamiclib \
  -install_name @loader_path/libnvg_vulkan.dylib inproc/nvg_loader.c inproc/nvg_icd.c -o ../build/libnvg_vulkan.dylib
# Worktrees do not contain generated ELF inventories. Regenerate from the actual
# pinned vendor files rather than depending on another checkout's reports.
bash prepare_inproc_inventory.sh
(cd .. && python3 inproc_manifest.py \
  --driver-dir "$DRIVER_DIR" \
  --inventory build/inproc-inventory/icd-report.json \
  --extra-inventory build/inproc-inventory/eglcore-report.json \
  --extra-inventory build/inproc-inventory/glvkspirv-report.json \
  --output build/nvg-closure-620.70.06.manifest)
# Stage 149: xnu-nvg's own NVML (libnvidia-ml.so.1 for the guest, link id 37), a host module loaded on the guest's first
# dlopen of that name. nvml_tables.h is generated from the pinned NVIDIA NVML (gen_nvml_tables.py checks its sha256).
if [[ -f "$DRIVER_DIR/libnvidia-ml.so.620.70.06" ]]; then
  python3 nvml/gen_nvml_tables.py "$DRIVER_DIR/libnvidia-ml.so.620.70.06" nvml/nvml_tables.h >/dev/null
fi
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers -fvisibility=hidden -dynamiclib \
  -install_name @loader_path/libnvg_nvml.dylib nvml/nvg_nvml.c nvml/nvml_rm_backend.c -o ../build/libnvg_nvml.dylib
"${cc[@]}" -std=c11 -O1 -g -Wall -Wextra -Werror -Wno-missing-field-initializers -fsanitize=address,undefined \
  nvml/nvg_nvml.c nvml/nvml_rm_backend.c nvml/test_nvml.c -o ../build/test_nvml
if [ "$(printenv NVG_BUILD_ONLY || echo 0)" = 1 ]; then
  echo "NVML_TEST SKIPPED: NVG_BUILD_ONLY=1 (compile-only phase)"
else
  ../build/test_nvml 2>/dev/null | tail -1
fi
# Stage 146: optional libcuda.so.1, mapped only when the vendor closure dlopen()s it.
(cd .. && python3 inproc_manifest.py --driver-dir "$DRIVER_DIR" --optional libcuda.so.620.70.06 --output build/nvg-optional-libcuda.manifest)
# libnvidia-rtcore (id 33), dlopen()ed by libcuda on RT devices; its libgcc_s unwinder imports go to unwind_bridge.c.
(cd .. && python3 inproc_manifest.py --driver-dir "$DRIVER_DIR" --optional libnvidia-rtcore.so.620.70.06 --output build/nvg-optional-rtcore.manifest)
# libnvidia-ptxjitcompiler (id 34), dlopen()ed by libcuda to compile PTX (cuModuleLoadData, vkCreateCuModuleNVX).
(cd .. && python3 inproc_manifest.py --driver-dir "$DRIVER_DIR" --optional libnvidia-ptxjitcompiler.so.620.70.06 --output build/nvg-optional-ptxjit.manifest)
# Stage 149: optional NGX core and DLSS modules are included only when the pinned local vendor pack contains them.
(cd .. && python3 inproc_manifest.py --driver-dir "$DRIVER_DIR" --optional libnvidia-ngx.so.620.70.06 --output build/nvg-optional-ngx.manifest)
(cd .. && python3 inproc_manifest.py --driver-dir "$DRIVER_DIR" --optional libnvidia-ngx-dlss.so.310.9.16 --output build/nvg-optional-dlss.manifest)
# Stage 149 NGX test probe (id 38), only when it was copied into the driver root for an NGX round.
if [[ -f "$DRIVER_DIR/libnvg_ngx_probe.so" ]]; then
  (cd .. && python3 inproc_manifest.py --driver-dir "$DRIVER_DIR" --optional libnvg_ngx_probe.so --output build/nvg-optional-ngxprobe.manifest)
else rm -f ../build/nvg-optional-ngxprobe.manifest; fi
# Stage 149: DLSS SDK 310.9.16 Ray Reconstruction (39) and Frame Generation (40) snippets, and the driver's builtin
# Ray Reconstruction snippet (41), each only when present in the driver root.
for pair in dlssd:libnvidia-ngx-dlssd.so.310.9.16 dlssg:libnvidia-ngx-dlssg.so.310.9.16 builtindlssd:libnvidia-ngx-builtin-dlssd.so.310.9.0; do
  stem=${pair%%:*}; file=${pair#*:}
  if [[ -f "$DRIVER_DIR/$file" ]]; then
    (cd .. && python3 inproc_manifest.py --driver-dir "$DRIVER_DIR" --optional "$file" --output "build/nvg-optional-$stem.manifest")
  else rm -f "../build/nvg-optional-$stem.manifest"; fi
done
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers -I"${NVG_VULKAN_INCLUDE:-$(cd .. && pwd)/vendor-local/Vulkan-Headers/include}" inproc/test_inproc_icd.c -o ../build/test_inproc_icd
# Stage 146 physical probe of the optional module (ray queries, VK_NVX_binary_import, capability dump).
python3 inproc/gen_rt_probe_spv.py >/dev/null
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers -I"${NVG_VULKAN_INCLUDE:-$(cd .. && pwd)/vendor-local/Vulkan-Headers/include}" -Iinproc inproc/test_rt_probe.c -o ../build/test_rt_probe
# Sparse resources probe for the NVGMetal ASTC/sparse/tile design (metal/docs/11-astc-sparse-tile.md).
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers -I"${NVG_VULKAN_INCLUDE:-$(cd .. && pwd)/vendor-local/Vulkan-Headers/include}" -I../metal/core inproc/test_sparse_probe.c ../metal/core/nvg_sparse.c ../metal/core/nvg_rules.c -o ../build/test_sparse_probe
nm -gU ../build/libnvg_vulkan.dylib | grep -E 'vk_icd|nvg_backend' 
echo "INPROC_BUILD PASS $(cd ../build && pwd)/libnvg_vulkan.dylib"
