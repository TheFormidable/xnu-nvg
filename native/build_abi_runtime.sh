#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p ../build
case "$(uname -s)" in
 Darwin)
   [[ $(uname -m) == x86_64 ]] || { echo "Intel macOS required" >&2; exit 2; }
   compiler=(xcrun --sdk macosx clang -arch x86_64)
   opts=(-dynamiclib)
   out=../build/libnvg_abi.dylib
   ;;
 Linux)
   compiler=(cc)
   opts=(-shared -fPIC)
   out=../build/libnvg_abi.so
   ;;
 *) echo "Unsupported host" >&2; exit 2;;
esac
tmp="$out.tmp.$$"
trap 'rm -f "$tmp"' EXIT
echo "Building ABI runtime: $out"
"${compiler[@]}" --version
"${compiler[@]}" -std=c11 -O2 -Wall -Wextra -Werror "${opts[@]}" linux_runtime.c -o "$tmp"
test -s "$tmp"
python3 - "$tmp" <<'PY'
import ctypes
import sys
from pathlib import Path
lib = ctypes.CDLL(str(Path(sys.argv[1]).resolve()))
for name in ('malloc','calloc','realloc','free','malloc_usable_size','posix_memalign','errno_location','clock_gettime','gettimeofday'):
    getattr(lib,'nvg_'+name)
print("ABI_RUNTIME_LOAD PASS: required native exports")
PY
mv -f "$tmp" "$out"
echo "ABI_RUNTIME_BUILD PASS: $(cd ../build && pwd)/$(basename "$out")"
