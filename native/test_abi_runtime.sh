#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p ../build
cc -std=c11 -Wall -Wextra -Werror -O2 -pthread linux_runtime.c test_abi_runtime.c -o ../build/test_abi_runtime
../build/test_abi_runtime
