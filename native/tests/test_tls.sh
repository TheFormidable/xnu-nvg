#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p ../build
cc -std=c11 -Wall -Wextra -Werror -O2 -pthread tls_runtime.c tests/test_tls.c -o ../build/test_tls
../build/test_tls
