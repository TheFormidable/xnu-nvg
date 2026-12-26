#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Host-only validation for the independent xnu-nvg build. Real ICD/GPU probes are opt-in.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd -P)
WITH_REAL_ICD=0
WITH_GPU=0
usage() {
  cat <<'USAGE'
Usage: bash tools/test-independent.sh [--with-real-icd] [--with-gpu]

Default: host-only ABI, TLS, RMT, S3, NVML, NGI-refusal and AIR2NVVM fixture tests.
--with-real-icd  additionally loads libnvg_vulkan.dylib and enumerates the RTX 5050 via one VkInstance.
--with-gpu       implies --with-real-icd and submits the bounded Vulkan fill/readback test.
                 A timed-out submission exits without freeing in-flight GPU objects.
USAGE
}
while [ "$#" -gt 0 ]; do
  case "$1" in
    --with-real-icd) WITH_REAL_ICD=1 ;;
    --with-gpu) WITH_GPU=1; WITH_REAL_ICD=1 ;;
    -h|--help) usage; exit 0 ;;
    *) usage >&2; echo "unknown argument: $1" >&2; exit 2 ;;
  esac
  shift
done

[ "$(uname -s)" = Darwin ] && [ "$(uname -m)" = x86_64 ] || {
  echo "NVG_TEST requires Intel macOS" >&2; exit 2;
}
[ "$(id -u)" != 0 ] || { echo "run as the logged-in user, never root" >&2; exit 2; }

OUT=$(printenv NVG_BUILD_OUT 2>/dev/null || true)
[ -n "$OUT" ] || OUT="$ROOT/build/independent"
mkdir -p "$OUT/logs"
OUT=$(cd "$OUT" && pwd -P)
LOG_DIR="$OUT/logs"
BUILD="$ROOT/build"
VULKAN_INCLUDE="${NVG_VULKAN_INCLUDE:-$ROOT/vendor-local/Vulkan-Headers/include}"
export VULKAN_INCLUDE

require_file() {
  [ -s "$1" ] || { echo "NVG_TEST missing build artifact: $1; run tools/build-independent.sh all first" >&2; exit 2; }
}
for f in "$BUILD/libnvg_abi.dylib" "$BUILD/libnvg_tls.dylib" "$BUILD/libnvg_vulkan.dylib" \
         "$BUILD/test_nvml" "$BUILD/test_inproc_icd" "$BUILD/test_nvg_ngi" "$BUILD/air2nvvm_lib_test"; do
  require_file "$f"
done
[ -r "$VULKAN_INCLUDE/vulkan/vulkan.h" ] || { echo "Vulkan headers missing: $VULKAN_INCLUDE" >&2; exit 2; }

if [ "$WITH_REAL_ICD" = 1 ]; then
  xcrun --sdk macosx clang -arch x86_64 -std=c11 -O2 -Wall -Wextra -Werror \
    -Wno-missing-field-initializers -I"$VULKAN_INCLUDE" \
    "$ROOT/native/inproc/test_icd_preflight.c" -o "$BUILD/test_icd_preflight"
  require_file "$BUILD/test_icd_preflight"
fi

unset NVG_BUILD_ONLY || true
: > "$OUT/test-summary.txt"
run() {
  name=$1
  shift
  echo "===== TEST $name ====="
  if "$@" 2>&1 | tee "$LOG_DIR/test-$name.log"; then
    echo "PASS $name" | tee -a "$OUT/test-summary.txt"
  else
    rc=$?
    echo "FAIL $name rc=$rc (see $LOG_DIR/test-$name.log)" | tee -a "$OUT/test-summary.txt"
    return "$rc"
  fi
}

run abi-runtime-load bash "$ROOT/native/build_abi_runtime.sh"
run abi-unit-suite bash "$ROOT/native/tests/test_abi_runtime.sh"
run tls-suite bash "$ROOT/native/tests/test_tls.sh"
run rmt-abi-suite bash "$ROOT/native/tests/test_rmt_table.sh"
run s3-host-suite bash "$ROOT/native/tests/test_s3_blob.sh"
run nvml-fixture "$BUILD/test_nvml"
run ngi-refusal-suite env -u NVG_RUNTIME_LIB bash "$ROOT/native/build_ngi.sh"
run air2nvvm-fixtures bash "$ROOT/shader/nvvm_graphics/air2nvvm/build_macos.sh"

if [ "$WITH_REAL_ICD" = 1 ]; then
  # Loads the vendor closure and enumerates the physical GPU; never creates VkDevice.
  run real-icd-preflight "$BUILD/test_icd_preflight" "$BUILD/libnvg_vulkan.dylib"
  run ngi-real-runtime env NVG_RUNTIME_LIB="$BUILD/libnvg_vulkan.dylib" bash "$ROOT/native/build_ngi.sh" --run
fi
if [ "$WITH_GPU" = 1 ]; then
  cycles=${NVG_GPU_TEST_CYCLES:-1}
  case "$cycles" in ''|*[!0-9]*) echo "NVG_GPU_TEST_CYCLES must be a positive integer" >&2; exit 2 ;; esac
  [ "$cycles" -ge 1 ] && [ "$cycles" -le 20 ] || { echo "NVG_GPU_TEST_CYCLES must be 1..20" >&2; exit 2; }
  run gpu-fill-readback "$BUILD/test_inproc_icd" "$BUILD/libnvg_vulkan.dylib" "$cycles"
fi

echo "NVG_TEST PASS"
echo "Summary: $OUT/test-summary.txt"
echo "Logs: $LOG_DIR/test-*.log"
