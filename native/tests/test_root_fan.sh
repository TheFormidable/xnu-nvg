#!/bin/sh
# Host test of the root rule for the fan helper (native/nvg_root.h). No GPU. Prints ROOT_FAN_TEST PASS.
set -eu
cd "$(dirname "$0")"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
${CC:-cc} -std=c11 -O2 -Wall -Wextra -Werror test_root_fan.c -o "$T/t"
"$T/t"
echo "ROOT_FAN_TEST PASS"
