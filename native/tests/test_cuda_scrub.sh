#!/bin/sh
# Host test of native/cuda/cuda_dylib_scrub.c (the GPU check that device memory does not carry one process's data to
# the next) against a stand-in card that outlives each process (test_cuda_scrub.c): what the program says of a card
# that zeroes its memory, of cards that do not, and of the runs that prove nothing. Prints CUDA_SCRUB_TEST PASS.
set -eu
cd "$(dirname "$0")"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
${CC:-cc} -std=c11 -O2 -Wall -Wextra -Werror -D_GNU_SOURCE -DSCRUB_BLOCK_MIB=1 -DSCRUB_POLL_MS=1 ../cuda/cuda_dylib_scrub.c test_cuda_scrub.c -o "$T/scrub"

# run MODE STATUS: the whole program on a new card
run() {
  rm -f "$T/card"; rc=0
  NVG_SCRUB_CARD="$T/card" NVG_SCRUB_FAKE=$1 "$T/scrub" > "$T/$1.txt" 2>&1 || rc=$?
  [ "$rc" = "$2" ] || { echo "CUDA_SCRUB_TEST FAIL $1: exit $rc, wanted $2"; cat "$T/$1.txt"; exit 1; }
}
# has MODE N REGEX: N lines of the run match
has() {
  n=$(grep -cE -- "$3" "$T/$1.txt" || true)
  [ "$n" = "$2" ] || { echo "CUDA_SCRUB_TEST FAIL $1: $n lines match, wanted $2: $3"; cat "$T/$1.txt"; exit 1; }
}
# lines MODE N: the run printed N lines
lines() {
  n=$(grep -c '' "$T/$1.txt" || true)
  [ "$n" = "$2" ] || { echo "CUDA_SCRUB_TEST FAIL $1: $n lines, wanted $2"; cat "$T/$1.txt"; exit 1; }
}
# 100 MiB card, 20 held by others: each process takes (100 + 12) / 2 = 56 blocks of 1 MiB and leaves 24 free; the two
# share at least 56 + 56 - 100 = 12 MiB wherever the blocks are. A block is 262144 words.
FILL='free 80 MiB of 100 MiB, 56 blocks of 1 MiB = 56 MiB written, pattern in 29360128/29360128 sampled words'
READ='free 80 MiB of 100 MiB, 56 blocks of 1 MiB = 56 MiB reserved and read without writing in [0-9.]+ s'
SURE='at least 12 MiB of it the process before wrote \(it wrote 56 MiB\)$'
CLEAN="^CUDA_SCRUB check PASS $READ: words with the pattern 0, not zero 0, of 14680064; $SURE"

# a card that zeroes memory: nothing of a process in the next, after a free and after a death
run scrub 0; lines scrub 5
has scrub 1 "^CUDA_SCRUB fill PASS $FILL; a block freed and reserved again here: pattern in 0, not zero 0 of 262144 words; frees it and leaves$"
has scrub 1 "^CUDA_SCRUB fill-keep PASS $FILL; a block freed and reserved again here: pattern in 0, not zero 0 of 262144 words; leaves with it reserved$"
has scrub 2 "$CLEAN"
has scrub 1 "^CUDA_SCRUB PASS no word of a process's memory in the next one's, after one that freed it and after one that left with it reserved$"

# a card that zeroes nothing: the words the two processes must share carry the pattern, both times; the block the
# first process freed and reserved again carries it too, and that alone is no failure
run none 1; lines none 5
has none 2 "^CUDA_SCRUB fill(-keep)? PASS $FILL; a block freed and reserved again here: pattern in 262144, not zero 262144 of 262144 words; "
has none 2 "^CUDA_SCRUB check FAIL $READ: words with the pattern 8388608, not zero 8388608, of 14680064; $SURE"
has none 1 '^CUDA_SCRUB FAIL with the first process freeing its memory \(status 1\)$'

# a card that zeroes what is freed and not what a dead process held
run onfree 1; lines onfree 5
has onfree 1 "$CLEAN"
has onfree 1 "^CUDA_SCRUB check FAIL $READ: words with the pattern 8388608, not zero 8388608, of 14680064; $SURE"
has onfree 1 '^CUDA_SCRUB FAIL with the first process leaving with its memory reserved \(status 1\)$'

# memory nobody wrote the pattern in and that is not zero: a failure too, told apart by its count (the 24 MiB the first
# process did not reach; the process that read them freed them, so the second pair finds them zeroed)
run dirty 1; lines dirty 5
has dirty 1 "^CUDA_SCRUB check FAIL $READ: words with the pattern 0, not zero 6291456, of 14680064; $SURE"
has dirty 1 "$CLEAN"
has dirty 1 '^CUDA_SCRUB FAIL with the first process freeing its memory \(status 1\)$'

# the driver refuses a block to the process that reads: said with the call and its error, and the second pair still runs
run refuse 1; lines refuse 5
has refuse 1 '^CUDA_SCRUB check REFUSED cuMemAlloc_v2\(&blocks\[nblocks\], BLOCK\) = 2 \(CUDA_ERROR_OUT_OF_MEMORY\)$'
has refuse 1 "$CLEAN"
has refuse 1 '^CUDA_SCRUB FAIL with the first process freeing its memory \(status 4\)$'

# a write that writes nothing: the first process says so and nothing is read after it
run nowrite 1; lines nowrite 3
has nowrite 1 '^CUDA_SCRUB fill FAIL free 80 MiB of 100 MiB, 56 blocks of 1 MiB = 56 MiB written, pattern in 0/29360128 sampled words; '
has nowrite 1 '^CUDA_SCRUB fill-keep FAIL '
has nowrite 0 '^CUDA_SCRUB check'
has nowrite 1 '^CUDA_SCRUB FAIL with the first process freeing its memory \(status 1\)$'

# a dead process's memory that takes a moment to come back: the next process waits for it
run slow 0; lines slow 5
has slow 1 "^CUDA_SCRUB check PASS free 80 MiB of 100 MiB \(waited [0-9.]+ s for it\), 56 blocks of 1 MiB = 56 MiB reserved and read without writing in [0-9.]+ s: words with the pattern 0, not zero 0, of 14680064; $SURE"
has slow 1 "$CLEAN"

# a dead process's memory that does not come back: nothing is proven after it, and the line has the free memory
run never 3; lines never 5
has never 1 "$CLEAN"
has never 1 '^CUDA_SCRUB check SKIP free 24 MiB of 100 MiB \(waited [0-9.]+ s for it\): a certain overlap takes 56 MiB a process and at least 16 MiB left free$'
has never 1 '^CUDA_SCRUB SKIP nothing proven: see the lines above$'

# a card with too little free for a certain overlap: nothing is reserved
run small 3; lines small 3
has small 1 '^CUDA_SCRUB fill SKIP free 60 MiB of 100 MiB \(waited [0-9.]+ s for it\): a certain overlap takes 56 MiB a process and at least 16 MiB left free$'
has small 1 '^CUDA_SCRUB fill-keep SKIP free 60 MiB of 100 MiB '
has small 0 '^CUDA_SCRUB check'
has small 1 '^CUDA_SCRUB SKIP nothing proven: see the lines above$'

# an argument it does not know
rc=0; "$T/scrub" bogus > "$T/usage.txt" 2>&1 || rc=$?
[ "$rc" = 2 ] && grep -q '^usage: ' "$T/usage.txt" || { echo "CUDA_SCRUB_TEST FAIL usage: exit $rc"; cat "$T/usage.txt"; exit 1; }
echo "CUDA_SCRUB_TEST PASS (9 cards)"
