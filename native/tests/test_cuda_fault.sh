#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Host test of native/cuda/cuda_dylib_fault.c (what CUDA does on the card when a process is killed, a kernel faults or
# unified memory storms) against a stand-in card (test_cuda_fault.c): what the program says of a card that recovers
# and of cards that do not. Prints CUDA_FAULT_TEST PASS. No GPU.
set -eu
cd "$(dirname "$0")"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
${CC:-cc} -std=c11 -O2 -Wall -Wextra -Werror -D_GNU_SOURCE -DFAULT_PAGES=8 -DFAULT_WAIT_MS=30000 ../cuda/cuda_dylib_fault.c test_cuda_fault.c -o "$T/fault"

# run CARD TEST STATUS
run() {
  rm -f "$T/mark"; rc=0
  NVG_FAULT_MARK="$T/mark" NVG_FAULT_FAKE=$1 "$T/fault" "$2" > "$T/out.txt" 2>&1 || rc=$?
  [ "$rc" = "$3" ] || { echo "CUDA_FAULT_TEST FAIL $1 $2: exit $rc, wanted $3"; cat "$T/out.txt"; exit 1; }
}
has() { grep -qE -- "$1" "$T/out.txt" || { echo "CUDA_FAULT_TEST FAIL no line matches: $1"; cat "$T/out.txt"; exit 1; }; }

run ok paginas 0;      has '^CUDA_FAULT paginas PASS'; has 'CHILD PAGES PASS 8 pages, 3 rounds, wrong words 0'
run badpage paginas 1; has '^CUDA_FAULT paginas FAIL'; has 'wrong words 1,'
run ok matar 0;        has '^CUDA_FAULT matar PASS killed process gone in [0-9.]+ s \(status 137\), a new process works .*the driver cut its kernel'
run idle matar 1;      has '^CUDA_FAULT matar FAIL the kernel never ran'
run ok ilegal 0;       has '^CUDA_FAULT ilegal PASS faulting process got 700, a new process works, the neighbour did not notice'; has 'CHILD SAMEPROC INFO new context in the same process: works'
run sticky ilegal 1;   has '^CUDA_FAULT ilegal FAIL faulting process got 700, a new process FAILS, the neighbour did not notice'
run spreads ilegal 1;  has '^CUDA_FAULT ilegal FAIL faulting process got 700, a new process FAILS, the neighbour was HIT by it'
run silent ilegal 1;   has '^CUDA_FAULT ilegal FAIL faulting process did not report 700'
run ok bogus 2;        has '^usage: '
echo "CUDA_FAULT_TEST PASS (6 cards)"
