#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")"
out=$(mktemp -d); trap 'rm -rf "$out"' EXIT
${CC:-cc} -std=gnu11 -Wall -Wextra -Werror -O2 -pthread test_note_pipe.c -o "$out/t"
"$out/t"
