#!/bin/bash
# Build-only, no root, no install or GPU execution. K1-30 candidate.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
[ "$(uname -s)" = Darwin ] && [ "$(uname -m)" = x86_64 ] || { echo "Intel macOS required" >&2; exit 2; }
[ "$(id -u)" != 0 ] || { echo "Run as your normal user" >&2; exit 2; }
OGKM=$(cd "${1:?usage: $0 OGKM_TREE VENDOR_LOCAL OUT_DIR}" && pwd -P)
VENDOR=$(cd "${2:?vendor-local directory}" && pwd -P)
mkdir -p "${3:?output directory}"
OUT=$(cd "$3" && pwd -P)
[ -z "$(git status --porcelain --untracked-files=no)" ] || { echo "Tracked files modified; use a clean worktree"; exit 2; }
grep -Eq '^NVIDIA_VERSION *= *620\.70\.06' "$OGKM/version.mk"
[ -r "$VENDOR/620.70.06/libnvidia-ml.so.620.70.06" ] || { echo "Missing pinned vendor-local/620.70.06"; exit 2; }
if [ ! -e "$ROOT/vendor-local" ] && [ ! -L "$ROOT/vendor-local" ]; then ln -s "$VENDOR" "$ROOT/vendor-local"; fi
[ "$(cd "$ROOT/vendor-local" && pwd -P)" = "$VENDOR" ] || { echo "vendor-local points elsewhere"; exit 2; }
export LLVM_CONFIG="${LLVM_CONFIG:-/opt/local/libexec/llvm-20/bin/llvm-config}"
export NVG_VULKAN_INCLUDE="${NVG_VULKAN_INCLUDE:-$HOME/nullmoth-claude/build2/build/gpu-src/mesa/include}"
[ -x "$LLVM_CONFIG" ] && [ -r "$NVG_VULKAN_INCLUDE/vulkan/vulkan_core.h" ] || { echo "Set LLVM_CONFIG and NVG_VULKAN_INCLUDE"; exit 2; }
[ -x "$(dirname "$LLVM_CONFIG")/llvm-as" ] || { echo "Missing llvm-as"; exit 2; }
git rev-parse HEAD | tee "$OUT/commit.txt"
run() { local name=$1; shift; "$@" 2>&1 | tee "$OUT/$name.log"; }
run air bash research/nvvm_graphics/air2nvvm/build_macos.sh
run static-init sh research/nvvm_graphics/tools/check_static_init.sh "$ROOT/build/air2nvvm" "$(dirname "$LLVM_CONFIG")/llvm-as"
run runtime bash native/build_inproc.sh
run runtime-test bash native/test_abi_runtime.sh
run metal bash metal/frontal/build_macos.sh "$OUT/metal"
run pack bash metal/install/make_bundle.sh --validation "$OUT/metal" "$ROOT/build"
run metal-check bash metal/install/nvgmetal_install.sh check "$OUT/metal/install-validation/NVGMetal.bundle"
run accel bash kernel/accel/kext/build_kext.sh "$OGKM" "$OUT/accel"
run fb bash kernel/nvgfb/build_kext.sh target "$OGKM" "$OUT/fb"
run accel-host sh kernel/accel/host/run_host.sh "$OUT/accel-host"
run fb-host bash kernel/nvgfb/host/run_host_tests.sh "$OGKM" "$OUT/fb-host"
echo "K1-30 BUILD PASS (CPU only); no installation or GPU test performed."
