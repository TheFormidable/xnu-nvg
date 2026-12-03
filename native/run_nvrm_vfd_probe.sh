#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
[[ $(uname -s) == Darwin && $(uname -m) == x86_64 ]] || { echo 'Requires Intel macOS'; exit 2; }
mkdir -p ../build
xcrun --sdk macosx clang -arch x86_64 -std=c11 -O2 -Wall -Wextra -Werror -pthread -framework IOKit -framework CoreFoundation linux_runtime.c vfd.c guest_fd.c uvm_fd.c nvrm_vfd_probe.c -o ../build/nvrm_vfd_probe
../build/nvrm_vfd_probe

cd ..
python3 nvrm_runtime_probe.py
