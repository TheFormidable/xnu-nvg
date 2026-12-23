#!/bin/bash
# run_to.sh SECONDS cmd... : run with a hard wall-clock limit (no coreutils timeout on this Mac)
t=$1; shift
"$@" & pid=$!
( sleep "$t"; kill -9 $pid 2>/dev/null ) & w=$!
wait $pid; rc=$?
kill $w 2>/dev/null; wait $w 2>/dev/null
exit $rc
