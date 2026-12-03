#!/bin/sh
# Deterministic SPIR-V corpus for comparing the proprietary compiler paths.
set -eu
cd "$(dirname "$0")"
for s in *.vert *.frag; do
  glslangValidator -V --target-env vulkan1.2 -o "$s.spv" "$s" >/dev/null
  spirv-val --target-env vulkan1.2 "$s.spv"
done
sha256sum *.spv > SHA256SUMS
