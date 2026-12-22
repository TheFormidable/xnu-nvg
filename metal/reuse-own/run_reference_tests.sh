#!/bin/sh
# Historical comparison tests only. This tree is not part of NVGMetal production or its default test runner.
set -eu
root=$(cd "$(dirname "$0")/../.." && pwd)
out=${TMPDIR:-/tmp}/nvg-reference-test.$$
cc=${CC:-cc}
trap 'rm -f "$out" "$out.log"' EXIT

n=0
for t in "$root"/metal/reuse-own/tests/test_*.c; do
    $cc -std=c11 -D_GNU_SOURCE -O1 -g -Wall -Wextra -pthread -fsanitize=address,undefined -fno-sanitize-recover=all \
        -I"$root/metal/reuse-own" -o "$out" "$t"
    "$out" > "$out.log" 2>&1 || { cat "$out.log"; echo "reference FAIL: $(basename "$t")"; exit 1; }
    n=$((n + 1))
done
echo "reference header tests: $n passed"

