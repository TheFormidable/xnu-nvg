#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
[[ $(uname -s) == Darwin && $(uname -m) == x86_64 ]] || { echo 'Requires Intel macOS'; exit 2; }
mkdir -p ../build
xcrun clang -arch x86_64 -O2 -Wall -Wextra -Werror -framework IOKit -framework CoreFoundation nvrm_caps.c -o ../build/nvrm_caps
