#!/bin/sh
# Capa de validación con syncval que entiende las esperas de host sobre semáforos timeline (>= 1.3.296).
# La de Ubuntu 24.04 (1.3.275) no las ve: las liberaciones diferidas (nvg_pq_retired) y los búferes que reusan su
# memoria salen como SYNC-HAZARD falsos. Uso: eval "$(tools/ci/vvl_reciente.sh DIR)"  -> exporta VK_LAYER_PATH.
set -e
dir=${1:-/tmp/vvl}
deb=vulkan-validationlayers_1.4.321.0-1_amd64.deb
mkdir -p "$dir/ld"
if [ ! -f "$dir/x/usr/lib/x86_64-linux-gnu/libVkLayer_khronos_validation.so" ]; then
    curl -fsSL -o "$dir/$deb" "http://archive.ubuntu.com/ubuntu/pool/universe/v/vulkan-validationlayers/$deb" >&2
    dpkg-deb -x "$dir/$deb" "$dir/x"
fi
sed "s#\"library_path\": \"[^\"]*\"#\"library_path\": \"$dir/x/usr/lib/x86_64-linux-gnu/libVkLayer_khronos_validation.so\"#" \
    "$dir/x/usr/share/vulkan/explicit_layer.d/VkLayer_khronos_validation.json" > "$dir/ld/VkLayer_khronos_validation.json"
echo "export VK_LAYER_PATH=$dir/ld"
