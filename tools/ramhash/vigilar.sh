#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Watches the pages of macOS's library cache that are in RAM (~5 GB) while something else is tested: says between which
# two moments one went bad and keeps it. Only reads; no sudo, no GPU, no lock. Stop it with Ctrl+C.
# Known page: with RestrictEvents renaming the CPU (no revcpu=0), dyld_shared_cache_x86_64h +0xe5bc000 differs on purpose.
#   tools/ramhash/vigilar.sh [SECONDS BETWEEN PASSES, 120] [PASSES, 0 = until stopped]
# Exit: 0 all passes clean, 1 a page went bad (folder printed), 2 it could not check.
set -u
here=$(cd "$(dirname "$0")" && pwd)
every=${1:-120}; passes=${2:-0}
out=${RAMHASH_DIR:-$HOME/xnu-nvg-work/ramhash}/vigilar-$(date +%Y%m%d-%H%M%S)
mkdir -p "$out" && cd "$out" || exit 2
libs=-lcrypto; [ "$(uname)" = Darwin ] && libs=
${CC:-cc} -O2 -o cachecheck "$here/cachecheck.c" $libs || exit 2
files=()
for f in ${RAMHASH_FILES:-/System/Cryptexes/OS/System/Library/dyld/dyld_shared_cache_x86_64h*}; do
  case $f in *.map|*.atlas) ;; *) files+=("$f") ;; esac
done
all=-a; good="(ninguna)"; n=0
while :; do
  t=$(date '+%F %T')
  nice ./cachecheck $all "${files[@]}" > pasada.txt 2>&1; rc=$?
  echo "$t rc=$rc $(tail -1 pasada.txt)" | tee -a registro.txt
  if [ $rc = 1 ]; then
    cat pasada.txt >> registro.txt
    echo "MAL: entre $good y $t. Paginas guardadas en $out" | tee -a registro.txt
    exit 1
  fi
  [ $rc = 0 ] || { cat pasada.txt; exit 2; }
  good=$t; all=; n=$((n + 1))
  [ "$passes" != 0 ] && [ $n -ge "$passes" ] && exit 0
  sleep "$every"
done
