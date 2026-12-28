#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Host test of tools/pjobs.sh: every job runs, a failure is reported once, no more than NVG_JOBS at a time.
set -euo pipefail
X=$(cd "$(dirname "$0")" && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
NVG_JOBS=3; . "$X/pjobs.sh"
running() { echo $#; }   # a glob alone: ls would fail on a folder another job removed meanwhile
job() { mkdir "$T/run.$1"; running "$T"/run.* >> "$T/seen"; sleep 0.1; rmdir "$T/run.$1"; : > "$T/done.$1"; [ "$1" != "${BAD:-}" ]; }
for i in 1 2 3 4 5 6 7 8; do par job $i; done
par_wait || { echo "PJOBS FAIL: a good batch failed"; exit 1; }
[ "$(ls "$T"/done.* | wc -l)" -eq 8 ] || { echo "PJOBS FAIL: not every job ran"; exit 1; }
[ "$(sort -n "$T/seen" | tail -1)" -le 3 ] || { echo "PJOBS FAIL: more than NVG_JOBS at once"; exit 1; }
rm -f "$T"/done.*; BAD=2
for i in 1 2 3 4 5; do par job $i; done
! par_wait || { echo "PJOBS FAIL: a failed job was not reported"; exit 1; }
par_wait || { echo "PJOBS FAIL: the failure was reported twice"; exit 1; }
echo "PJOBS PASS"
