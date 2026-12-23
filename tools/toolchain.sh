#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# toolchain.sh: the build tools in vendor-local/toolchain, with no Homebrew, MacPorts or sudo: LLVM 20.1.8 (headers and
# static libraries, for air2nvvm), static zstd, xz, cmake, ccache and Python 3.12, prebuilt from conda-forge through micromamba
# (pinned by version and SHA-256). Downloaded once (~170 MB). Source it: ". tools/toolchain.sh" sets PATH and LLVM_CONFIG.
# XNVG_SYSTEM_TOOLS=1 keeps the Mac's own tools instead.
nvg_toolchain() {
  local root mm env v=2.10.0-0 sha=7145a006d7885546b4e3fdfb5115eafa8a8a19b7e11f3d1fdb7ae3ac25bae2dc
  root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)/vendor-local/toolchain"
  mm=$root/micromamba; env=$root/env
  if [ ! -f "$env/.listo" ]; then
    mkdir -p "$root" || return 1
    curl -fsSL --retry 3 -o "$mm" "https://github.com/mamba-org/micromamba-releases/releases/download/$v/micromamba-osx-64" || return 1
    echo "$sha  $mm" | shasum -a 256 -c --quiet || { echo "toolchain: micromamba no coincide con su SHA-256" >&2; return 1; }
    chmod +x "$mm" || return 1
    rm -rf "$env"; mkdir -p "$root/home" || return 1
    # micromamba notes each environment it makes in the home folder (~/.conda/environments.txt) and opens a package
    # folder there (~/.mamba): it is given a home of its own, so that nothing is left outside vendor-local
    HOME="$root/home" "$mm" create -y -q --no-rc -r "$root/root" -p "$env" --override-channels -c conda-forge \
      llvmdev=20.1.8 llvm-tools=20.1.8 zstd zstd-static xz cmake python=3.12 ccache || return 1
    : > "$env/.listo"
  fi
  export PATH="$env/bin:$PATH" LLVM_CONFIG="$env/bin/llvm-config"
  "$LLVM_CONFIG" --version >/dev/null || return 1
  if [ -x "$env/bin/ccache" ]; then export NVG_CCACHE="${NVG_CCACHE:-$env/bin/ccache}"; fi   # RM and UVM objects are reused
  echo "toolchain: LLVM $("$LLVM_CONFIG" --version) en $env"
}
nvg_toolchain
