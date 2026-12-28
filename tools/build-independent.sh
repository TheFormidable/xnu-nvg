#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Prepare pinned dependencies and build the independent xnu-nvg stack on Intel macOS.
# No tests, GPU execution, kext installation, boot-args changes, or EFI/USB writes.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd -P)
DRIVER_VERSION=${NVG_DRIVER_VERSION:-620.85.02}
case "$DRIVER_VERSION" in 620.70.06|620.85.02) ;; *) echo "unsupported NVG_DRIVER_VERSION: $DRIVER_VERSION" >&2; exit 2;; esac
MODE=all
INSTALL_TOOLS=0
TEST_ARGS=()
usage() {
  cat <<'USAGE'
Usage: bash tools/build-independent.sh [setup|build|all|test] [--install-tools] [--with-real-icd] [--with-gpu]

  setup          Prepare the pinned vendor/toolchain environment only.
  build          Prepare missing dependencies, then compile the project.
  all            Same as build (default; compile-only, no tests or GPU work).
  test           Run host-only tests against the existing build artifacts.
  --with-real-icd  In test mode, load the real facade and enumerate the NVIDIA GPU (no VkDevice).
  --with-gpu       In test mode, also create a VkDevice and submit a bounded GPU fill/readback.
  --install-tools  Install missing LLVM/xz/zstd/Python and Apple's Metal Toolchain.
                  On Intel, install MacPorts first if no package manager exists.
                  Apple Command Line Tools must be installed separately (the script requests them).

Environment overrides:
  NVG_OGKM_TREE, NVG_VENDOR_ROOT, NVG_DRIVER_DIR, NVG_VULKAN_HEADERS_DIR,
  NVG_VULKAN_INCLUDE, NVG_DRIVER_ARCHIVE, NVG_DRIVER_VERSION (default 620.85.02),
  LLVM_CONFIG, NVG_READELF, NVG_BUILD_OUT.
USAGE
}
die() { echo "NVG_BUILD ERROR: $*" >&2; exit 2; }
while [ "$#" -gt 0 ]; do
  case "$1" in
    setup|build|all|test) MODE=$1 ;;
    --install-tools) INSTALL_TOOLS=1 ;;
    --with-real-icd|--with-gpu) TEST_ARGS+=("$1") ;;
    -h|--help) usage; exit 0 ;;
    *) usage >&2; die "unknown argument: $1" ;;
  esac
  shift
done
if [ "$MODE" != test ] && [ "${#TEST_ARGS[@]}" -gt 0 ]; then
  die "--with-real-icd/--with-gpu are valid only with the test mode"
fi

PATH="/opt/local/bin:/opt/local/sbin:/usr/local/bin:/usr/local/sbin:/opt/homebrew/bin:/opt/homebrew/sbin:$PATH"
export PATH
[ "$(uname -s)" = Darwin ] || die "macOS only; the kext targets require Kernel.framework"
[ "$(uname -m)" = x86_64 ] || die "Intel x86_64 macOS is required"
[ "$(id -u)" != 0 ] || die "run as the normal user, never root"
if ! command -v xcrun >/dev/null 2>&1; then
  echo "Xcode Command Line Tools are not installed; requesting Apple's installer..."
  xcode-select --install >/dev/null 2>&1 || true
  die "finish the Command Line Tools installation, then rerun this command"
fi
xcode-select -p >/dev/null 2>&1 || die "Xcode is not selected; run xcode-select --switch /Library/Developer/CommandLineTools"
SDK=$(xcrun --sdk macosx --show-sdk-version)
SDK_MAJOR=$(printf '%s' "$SDK" | cut -d. -f1)
[ "$SDK_MAJOR" -ge 26 ] || die "macOS 26 SDK required (found $SDK); select/install Xcode or Command Line Tools that ship the 26 SDK"
xcrun --find clang >/dev/null
xcrun --find clang++ >/dev/null

# NVGMetal's compile probes require Apple's separately downloadable Metal Toolchain.
metal_toolchain_ok() {
  local probe_root probe_dir
  probe_root="${TMPDIR:-/tmp}"
  [ -d "$probe_root" ] || probe_root=/tmp
  probe_dir=$(mktemp -d "$probe_root/nvg-metal-toolchain.XXXXXX") || return 1
  cat > "$probe_dir/probe.metal" <<'METAL'
#include <metal_stdlib>
using namespace metal;
kernel void nvg_toolchain_probe(device uint *out [[buffer(0)]],
                                uint id [[thread_position_in_grid]]) {
  out[id] = id;
}
METAL
  if ! xcrun --sdk macosx metal -c "$probe_dir/probe.metal" -o "$probe_dir/probe.air" >"$probe_dir/metal.log" 2>&1; then
    echo "Metal compiler probe failed:" >&2
    cat "$probe_dir/metal.log" >&2
    rm -rf "$probe_dir"
    return 1
  fi
  if ! xcrun --sdk macosx metallib "$probe_dir/probe.air" -o "$probe_dir/probe.metallib" >"$probe_dir/metallib.log" 2>&1; then
    echo "metallib link probe failed:" >&2
    cat "$probe_dir/metallib.log" >&2
    rm -rf "$probe_dir"
    return 1
  fi
  rm -rf "$probe_dir"
  return 0
}
if ! metal_toolchain_ok; then
  if [ "$INSTALL_TOOLS" = 1 ]; then
    command -v xcodebuild >/dev/null 2>&1 || die "xcodebuild is missing; install full Xcode, then run: xcodebuild -downloadComponent MetalToolchain"
    echo "Metal Toolchain missing; downloading Apple's Metal Toolchain component..."
    xcodebuild -downloadComponent MetalToolchain
    metal_toolchain_ok || die "Metal Toolchain download finished but metal/metallib are still unavailable; run: xcodebuild -downloadComponent MetalToolchain"
  else
    die "Metal Toolchain missing; run: xcodebuild -downloadComponent MetalToolchain, then rerun this build"
  fi
fi

# On Intel macOS, Homebrew is not supported by the current upstream installer.
# Prefer MacPorts; never invoke the Apple Silicon-only Homebrew bootstrap on x86_64.
if [ "$INSTALL_TOOLS" = 1 ] && [ -z "${LLVM_CONFIG:-}" ] && ! command -v brew >/dev/null 2>&1 && ! command -v port >/dev/null 2>&1; then
  die "no package manager found on Intel. Install MacPorts for this macOS release from https://www.macports.org/install.php, then rerun: bash tools/build-independent.sh all --install-tools. Alternatively install LLVM 20, xz, zstd and Python 3.9+ manually and rerun without --install-tools."
fi

python_ok() {
  command -v python3 >/dev/null 2>&1 && python3 -c 'import sys; sys.exit(0 if sys.version_info >= (3,9) else 1)'
}
if ! python_ok; then
  if [ "$INSTALL_TOOLS" = 1 ]; then
    if command -v port >/dev/null 2>&1; then
      sudo port install python312
      sudo port select --set python3 python312
    elif command -v brew >/dev/null 2>&1; then
      brew install python@3.12
      PATH="$(brew --prefix python@3.12)/bin:$PATH"
      export PATH
    fi
  fi
  python_ok || die "Python 3.9+ required; rerun with --install-tools or install Python 3.9+"
fi
for tool in git curl shasum xz zstd realpath nm otool codesign plutil kmutil; do
  command -v "$tool" >/dev/null 2>&1 || {
    if [ "$tool" = xz ] || [ "$tool" = zstd ]; then
      if [ "$INSTALL_TOOLS" = 1 ]; then
        if command -v port >/dev/null 2>&1; then sudo port install xz zstd
        elif command -v brew >/dev/null 2>&1; then brew install xz zstd
        else die "install xz and zstd with Homebrew or MacPorts"
        fi
        command -v "$tool" >/dev/null 2>&1 || die "$tool still missing after package installation"
      else
        die "$tool is missing; install it or rerun with --install-tools"
      fi
    else die "required tool missing: $tool"; fi
  }
done

LC=$(printenv LLVM_CONFIG 2>/dev/null || true)
if [ -n "$LC" ]; then
  LC=$(command -v "$LC" 2>/dev/null || printf '%s' "$LC")
fi
if [ -z "$LC" ]; then
  for p in \
    /opt/local/libexec/llvm-20/bin/llvm-config \
    /usr/local/opt/llvm@20/bin/llvm-config \
    /opt/local/libexec/llvm-21/bin/llvm-config \
    /usr/local/opt/llvm@21/bin/llvm-config \
    /usr/local/opt/llvm/bin/llvm-config; do
    # air2nvvm uses the LLVM 20 API (Intrinsic::getOrInsertDeclaration, iterator insertion): an older one already on
    # the Mac (a CI runner ships llvm@18) is skipped, not taken
    if [ -x "$p" ] && [ "$("$p" --version | cut -d. -f1)" -ge 20 ]; then LC=$p; break; fi
  done
fi
if [ -z "$LC" ] && [ "$INSTALL_TOOLS" = 1 ]; then
  if command -v port >/dev/null 2>&1; then sudo port install llvm-20
  elif command -v brew >/dev/null 2>&1; then brew install llvm@20
  else die "LLVM 20+ missing; install llvm@20 with Homebrew or MacPorts"
  fi
  for p in /opt/local/libexec/llvm-20/bin/llvm-config /usr/local/opt/llvm@20/bin/llvm-config; do
    if [ -x "$p" ]; then LC=$p; break; fi
  done
fi
[ -n "$LC" ] && [ -x "$LC" ] || die "LLVM 20+ missing; set LLVM_CONFIG or install llvm@20"
LLVM_VERSION=$("$LC" --version)
LLVM_MAJOR=$(printf '%s' "$LLVM_VERSION" | cut -d. -f1)
[ "$LLVM_MAJOR" -ge 20 ] || die "LLVM 20+ required (air2nvvm); found $LLVM_VERSION"
LLVM_BIN=$(cd "$(dirname "$LC")" && pwd -P)
[ -x "$LLVM_BIN/llvm-as" ] || die "llvm-as missing beside $LC"
READ_ELF=$(printenv NVG_READELF 2>/dev/null || true)
[ -n "$READ_ELF" ] || READ_ELF="$LLVM_BIN/llvm-readelf"
READ_ELF=$(command -v "$READ_ELF" 2>/dev/null || printf '%s' "$READ_ELF")
[ -x "$READ_ELF" ] || die "llvm-readelf missing; set NVG_READELF"
export LLVM_CONFIG="$LC" NVG_READELF="$READ_ELF"
PATH="$LLVM_BIN:$PATH"
export PATH

VENDOR_ROOT=$(printenv NVG_VENDOR_ROOT 2>/dev/null || true)
[ -n "$VENDOR_ROOT" ] || VENDOR_ROOT="$ROOT/vendor-local"
mkdir -p "$VENDOR_ROOT"
VENDOR_ROOT=$(cd "$VENDOR_ROOT" && pwd -P)
DRIVER_DIR=$(printenv NVG_DRIVER_DIR 2>/dev/null || true)
[ -n "$DRIVER_DIR" ] || DRIVER_DIR="$VENDOR_ROOT/$DRIVER_VERSION"
[ "$(basename "$DRIVER_DIR")" = "$DRIVER_VERSION" ] || die "NVG_DRIVER_DIR must end in /$DRIVER_VERSION"
mkdir -p "$(dirname "$DRIVER_DIR")"
DRIVER_PARENT=$(cd "$(dirname "$DRIVER_DIR")" && pwd -P)
DRIVER_DIR="$DRIVER_PARENT/$DRIVER_VERSION"
VENDOR_ROOT="$DRIVER_PARENT"
OGKM=$(printenv NVG_OGKM_TREE 2>/dev/null || true)
[ -n "$OGKM" ] || OGKM="$VENDOR_ROOT/ogkm-$DRIVER_VERSION"
mkdir -p "$(dirname "$OGKM")"
OGKM="$(cd "$(dirname "$OGKM")" && pwd -P)/$(basename "$OGKM")"
VKH=$(printenv NVG_VULKAN_HEADERS_DIR 2>/dev/null || true)
[ -n "$VKH" ] || VKH="$VENDOR_ROOT/Vulkan-Headers"
mkdir -p "$(dirname "$VKH")"
VKH="$(cd "$(dirname "$VKH")" && pwd -P)/$(basename "$VKH")"

OGKM_TAG=$DRIVER_VERSION
OGKM_COMMIT=$(python3 -c 'from driver_versions import get_driver_info; print(get_driver_info("'"$DRIVER_VERSION"'").get("ogkm_commit", ""))')
VULKAN_TAG=v1.4.370
if [ ! -r "$OGKM/version.mk" ]; then
  [ ! -e "$OGKM" ] || die "OGKM path exists but has no version.mk: $OGKM"
  mkdir -p "$(dirname "$OGKM")"
  echo "Fetching NVIDIA open-gpu-kernel-modules $OGKM_TAG"
  git clone --depth 1 --branch "$OGKM_TAG" https://github.com/NVIDIA/open-gpu-kernel-modules.git "$OGKM"
fi
grep -Eq "^NVIDIA_VERSION *= *$DRIVER_VERSION$" "$OGKM/version.mk" || die "OGKM tree is not version $DRIVER_VERSION"
if git -C "$OGKM" rev-parse --is-inside-work-tree >/dev/null 2>&1; then
  OGKM_CHECKOUT=$(git -C "$OGKM" describe --tags --exact-match HEAD 2>/dev/null || true)
  [ "$OGKM_CHECKOUT" = "$OGKM_TAG" ] || die "OGKM checkout must be exactly tag $OGKM_TAG (found $OGKM_CHECKOUT)"
  [ -z "$(git -C "$OGKM" status --porcelain)" ] || die "OGKM tree is modified; use a clean pinned checkout"
  OGKM_REV=$(git -C "$OGKM" rev-parse HEAD)
  if [ -n "$OGKM_COMMIT" ]; then
    [ "$OGKM_REV" = "$OGKM_COMMIT" ] || die "OGKM must be NVIDIA signed-tag commit $OGKM_COMMIT (found $OGKM_REV)"
  fi
else
  [ -n "$(printenv NVG_OGKM_TREE 2>/dev/null || true)" ] || die "OGKM checkout has no Git metadata"
  OGKM_REV=external-version-file-only
  echo "WARNING: external OGKM tree has version.mk $DRIVER_VERSION but no Git commit to record"
fi

VK_OVERRIDE=$(printenv NVG_VULKAN_INCLUDE 2>/dev/null || true)
if [ -n "$VK_OVERRIDE" ]; then
  VK_INCLUDE=$(cd "$VK_OVERRIDE" && pwd -P)
  VK_TAG=external-override
  VK_REV=not-recorded
else
  if [ ! -r "$VKH/include/vulkan/vulkan_core.h" ]; then
    [ ! -e "$VKH" ] || die "Vulkan-Headers path exists but is incomplete: $VKH"
    mkdir -p "$(dirname "$VKH")"
    echo "Fetching Khronos Vulkan-Headers $VULKAN_TAG"
    git clone --depth 1 --branch "$VULKAN_TAG" https://github.com/KhronosGroup/Vulkan-Headers.git "$VKH"
  fi
  VK_CHECKOUT=$(git -C "$VKH" describe --tags --exact-match HEAD 2>/dev/null || true)
  [ "$VK_CHECKOUT" = "$VULKAN_TAG" ] || die "Vulkan-Headers must be exactly $VULKAN_TAG (found $VK_CHECKOUT)"
  [ -z "$(git -C "$VKH" status --porcelain)" ] || die "Vulkan-Headers checkout is modified"
  VK_INCLUDE="$VKH/include"
  VK_TAG=$VK_CHECKOUT
  VK_REV=$(git -C "$VKH" rev-parse HEAD)
fi
[ -r "$VK_INCLUDE/vulkan/vulkan_core.h" ] || die "missing vulkan_core.h under $VK_INCLUDE"
grep -q 'VK_KHR_pipeline_binary' "$VK_INCLUDE/vulkan/vulkan_core.h" || die "Vulkan headers lack VK_KHR_pipeline_binary"

DRIVER_OK=1
for lib in libEGL_nvidia libnvidia-eglcore libnvidia-glvkspirv libnvidia-ml; do
  [ -r "$DRIVER_DIR/$lib.so.$DRIVER_VERSION" ] || DRIVER_OK=0
done
[ -r "$DRIVER_DIR/firmware/manifest.json" ] || DRIVER_OK=0
if [ "$DRIVER_OK" != 1 ]; then
  [ ! -e "$DRIVER_DIR" ] || die "driver directory exists but is incomplete: $DRIVER_DIR; move it aside or set NVG_DRIVER_DIR to a fresh location"
  DRIVER_ARCHIVE=$(printenv NVG_DRIVER_ARCHIVE 2>/dev/null || true)
  if [ -n "$DRIVER_ARCHIVE" ]; then
    python3 "$ROOT/prepare_driver.py" --version "$DRIVER_VERSION" --archive "$DRIVER_ARCHIVE" --dest "$DRIVER_DIR"
  else
    python3 "$ROOT/prepare_driver.py" --version "$DRIVER_VERSION" --download --dest "$DRIVER_DIR"
  fi
fi
for lib in libEGL_nvidia libnvidia-eglcore libnvidia-glvkspirv libnvidia-ml; do
  [ -r "$DRIVER_DIR/$lib.so.$DRIVER_VERSION" ] || die "required vendor library missing: $DRIVER_DIR/$lib.so.$DRIVER_VERSION"
done
# DLSS comes from NVIDIA's own repository, not from the .run; optional (without it the package simply has no DLSS)
bash "$ROOT/tools/dlss.sh" "$DRIVER_DIR" || { [ $? = 1 ] || die "tools/dlss.sh: fichero inesperado"; echo "AVISO: se compila sin DLSS"; }
bash "$ROOT/tools/cuda-toolkit.sh" "$DRIVER_DIR" gccrt || echo "AVISO: se compila sin libstdc++/libgcc (sin voltaje de la GPU en NVMetrics)"
python3 "$ROOT/kernel/k1/gen_firmware_profile.py" --version "$DRIVER_VERSION" --firmware-dir "$DRIVER_DIR/firmware" --validate-only \
  || die "firmware profile is missing or does not match NVIDIA $DRIVER_VERSION"

export NVG_DRIVER_VERSION="$DRIVER_VERSION"
export NVG_FIRMWARE_DIR="$DRIVER_DIR/firmware"
export NVG_OGKM_TREE="$OGKM"
export NVG_VENDOR_ROOT="$VENDOR_ROOT"
export NVG_DRIVER_DIR="$DRIVER_DIR"
export NVG_VULKAN_INCLUDE="$VK_INCLUDE"
if [ "$MODE" = test ]; then
  unset NVG_BUILD_ONLY || true
else
  export NVG_BUILD_ONLY=1
fi

OUT=$(printenv NVG_BUILD_OUT 2>/dev/null || true)
[ -n "$OUT" ] || OUT="$ROOT/build/independent"
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd -P)
LOG_DIR="$OUT/logs"
mkdir -p "$LOG_DIR" "$OUT/kernel"
{
  echo "repository_commit $(git -C "$ROOT" rev-parse HEAD 2>/dev/null || echo unknown)"
  echo "host $(uname -a)"
  echo "macos_sdk $SDK"
  echo "llvm_config $LLVM_CONFIG"
  echo "llvm_version $LLVM_VERSION"
  echo "ogkm_tag $OGKM_TAG"
  echo "ogkm_commit $OGKM_REV"
  echo "vulkan_headers_tag $VK_TAG"
  echo "vulkan_headers_commit $VK_REV"
  echo "driver_dir $DRIVER_DIR"
  echo "driver_version $DRIVER_VERSION"
  echo "firmware_manifest_sha256 $(shasum -a 256 "$DRIVER_DIR/firmware/manifest.json" | awk '{print $1}')"
  echo "driver_lib_sha256 $(shasum -a 256 "$DRIVER_DIR/libEGL_nvidia.so.$DRIVER_VERSION" | awk '{print $1}')"
  echo "phase $MODE"
} > "$OUT/environment.txt"
echo "NVG environment ready: $OUT/environment.txt"
echo "OGKM: $OGKM_TAG | Vulkan-Headers: $VK_TAG | LLVM: $LLVM_VERSION | SDK: $SDK"
[ "$MODE" = setup ] && { echo "NVG_SETUP PASS (no compilation requested)"; exit 0; }
if [ "$MODE" = test ]; then
  if [ "${#TEST_ARGS[@]}" -gt 0 ]; then
    bash "$ROOT/tools/test-independent.sh" "${TEST_ARGS[@]}"
  else
    bash "$ROOT/tools/test-independent.sh"
  fi
  exit $?
fi
: > "$OUT/build-summary.txt"

run() {
  name=$1
  shift
  local t0=$SECONDS
  echo "===== BUILD $name ====="
  if "$@" 2>&1 | tee "$LOG_DIR/$name.log"; then
    echo "PASS $name $((SECONDS - t0))s" | tee -a "$OUT/build-summary.txt"
  else
    rc=$?
    echo "FAIL $name rc=$rc (see $LOG_DIR/$name.log)" | tee -a "$OUT/build-summary.txt"
    return "$rc"
  fi
}

run air2nvvm bash "$ROOT/shader/nvvm_graphics/air2nvvm/build_macos.sh"
run native-runtime bash "$ROOT/native/build_inproc.sh"
run native-ngi bash "$ROOT/native/build_ngi.sh" --build-only
run native-tools bash "$ROOT/native/build.sh"
run vulkan-caps-tool bash "$ROOT/native/build_caps_dump.sh"
run icd-caps-tool bash "$ROOT/native/inproc/build_icd_caps.sh"
run s3-pipeline-binary env NVG_PB_SHADER=1 bash "$ROOT/shader/nvvm_graphics/pb/build_macos.sh"
run nvgrm-plus-uvm bash "$ROOT/kernel/k1/build_kext.sh" "$OGKM" "$OUT/kernel/nvgrm" --uvm
run nvgdisplay bash "$ROOT/kernel/display/build_kext.sh" "$OGKM" "$OUT/kernel/nvgrm" "$OUT/kernel/nvgdisplay"
run nvgframebuffer bash "$ROOT/kernel/nvgfb/build_kext.sh" target "$OGKM" "$OUT/kernel/nvgframebuffer"
run nvgaccelerator bash "$ROOT/kernel/accel/kext/build_kext.sh" "$OGKM" "$OUT/kernel/nvgaccelerator"
run nvgacontrol bash "$ROOT/kernel/accel/control/build_kext.sh" "$OGKM" "$OUT/kernel/nvgacontrol"
run nvgmetal bash "$ROOT/metal/frontal/build_macos.sh" "$OUT/metal"

if [ -s "$OUT/metal/NVGMetal.bundle/Contents/Resources/compute-layout/rules.txt" ] &&
   [ -s "$OUT/metal/NVGMetal.bundle/Contents/Resources/compute-layout/layout.txt" ] &&
   [ -s "$OUT/metal/NVGMetal.bundle/Contents/Resources/graphics-layout/rules.txt" ] &&
   [ -s "$OUT/metal/NVGMetal.bundle/Contents/Resources/graphics-layout/vertex.txt" ] &&
   [ -s "$OUT/metal/NVGMetal.bundle/Contents/Resources/graphics-layout/fragment.txt" ]; then
  run nvgmetal-package bash "$ROOT/metal/install/make_bundle.sh" "$OUT/metal" "$ROOT/build"
else
  echo "SKIP nvgmetal-package: measured compute/graphics layouts are incomplete; frontal bundle was compiled" | tee -a "$OUT/build-summary.txt"
fi

if git -C "$OGKM" status --porcelain | grep -q .; then
  die "the pinned OGKM source tree became dirty during build; inspect it before continuing"
fi
echo "NVG_BUILD_ONLY PASS: compilation complete; no tests, GPU execution, install, or EFI/USB writes"
echo "Artifacts: $OUT"
echo "Native runtime: $ROOT/build"
