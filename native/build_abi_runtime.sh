#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p ../build
case "$(uname -s)" in
 Darwin) cc -std=c11 -O2 -Wall -Wextra -Werror -dynamiclib linux_runtime.c -o ../build/libnvg_abi.dylib;;
 Linux) cc -std=c11 -O2 -Wall -Wextra -Werror -shared -fPIC linux_runtime.c -o ../build/libnvg_abi.so;;
 *) echo "Unsupported host"; exit 2;;
esac
