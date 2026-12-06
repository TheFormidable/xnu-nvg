#!/bin/bash
# Build only: assumes the successful K1-30 AIR and runtime build remains.
# No install, no GPU execution; both kexts are built together.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
[ "$(uname -s)" = Darwin ] && [ "$(uname -m)" = x86_64 ] && [ "$(id -u)" != 0 ] || { echo "Intel macOS, normal user required" >&2; exit 2; }
OGKM=$(cd "${1:?OGKM_TREE}" && pwd -P)
mkdir -p "${2:?OUT_DIR}"
OUT=$(cd "$2" && pwd -P)
[ -z "$(git status --porcelain --untracked-files=no)" ] || { echo "Tracked files modified; use a clean worktree"; exit 2; }
grep -Eq '^NVIDIA_VERSION *= *620\.70\.06' "$OGKM/version.mk"
[ -r "$ROOT/build/libair2nvvm.a" ] && [ -r "$ROOT/build/libnvg_vulkan.dylib" ] &&
[ -r "$ROOT/build/nvg-closure-620.70.06.manifest" ] || { echo "Complete the K1-30 full build first"; exit 2; }
git rev-parse HEAD | tee "$OUT/commit.txt"
run() { local name=$1; shift; "$@" 2>&1 | tee "$OUT/$name.log"; }
run metal bash metal/frontal/build_macos.sh "$OUT/metal"
run buffer-spi "$OUT/metal/nvgmetal_buffer_spi" "$OUT/metal/NVGMetal.bundle"
run pack bash metal/install/make_bundle.sh --validation "$OUT/metal" "$ROOT/build"
run metal-check bash metal/install/nvgmetal_install.sh check "$OUT/metal/install-validation/NVGMetal.bundle"
run accel bash kernel/accel/kext/build_kext.sh "$OGKM" "$OUT/accel"
run fb bash kernel/nvgfb/build_kext.sh target "$OGKM" "$OUT/fb"
run accel-host sh kernel/accel/host/run_host.sh "$OUT/accel-host"
run fb-host bash kernel/nvgfb/host/run_host_tests.sh "$OGKM" "$OUT/fb-host"
echo "K1-32 BUILD PASS (CPU only); no installation or GPU test performed."
