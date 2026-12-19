# shellcheck shell=bash
# helpers for tools/tanda/{10,20,30}-*.sh (sourced): CHECK lines, ioreg reads, timeouts without coreutils' timeout
R=${1:-.}; mkdir -p "$R"
check() { echo "CHECK $1 $2 $3 — $4"; }                         # check PASS|FAIL|SKIP COMP "row" detail
tmo() { perl -e 'alarm shift; exec @ARGV' "$@"; }              # tmo SECS cmd...
ior() { tmo 20 ioreg -rxw0 -c "$1" -d1 2>/dev/null; }          # ior CLASS: its properties
prop() { printf '%s\n' "$1" | sed -n "s/.*\"$2\" = \(.*\)/\1/p" | head -1; }   # prop TEXT KEY: the raw value
lastboot() { tmo 90 log show --last boot --style compact --predicate "$1" 2>/dev/null | grep -v '^Timestamp' | grep -v 'log run noninteractively'; }   # without log's own line, which quotes the predicate
num() { local v; v=$(printf '%s\n' "$1" | grep -oE "\"$2\" ?= ?(0x[0-9a-f]+|[0-9]+)" | head -1 | cut -d= -f2); echo $(( ${v:-0} )); }   # num TEXT KEY (hex ok)
