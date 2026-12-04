#!/bin/bash
# Build the air2nvvm interposer for the stage-145 in-process loader (Intel macOS): build/libair2nvvm_hook.dylib
set -euo pipefail
cd "$(dirname "$0")"
[[ $(uname -s) == Darwin && $(uname -m) == x86_64 ]] || { echo "Intel macOS required" >&2; exit 2; }
X=$(cd ../../.. && pwd)
mkdir -p "$X/build"
xcrun --sdk macosx clang -arch x86_64 -std=gnu11 -O2 -Wall -Wextra -Werror -dynamiclib \
  -install_name @rpath/libair2nvvm_hook.dylib air2nvvm_hook.c -o "$X/build/libair2nvvm_hook.dylib"
nm -gU "$X/build/libair2nvvm_hook.dylib" | grep nvg_interpose_v1
echo "HOOK_BUILD PASS $X/build/libair2nvvm_hook.dylib $(shasum -a256 "$X/build/libair2nvvm_hook.dylib" | cut -c1-16)"
