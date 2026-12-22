# shellcheck shell=bash
# helpers for tools/tanda/{10,20,30}-*.sh (sourced): CHECK lines, ioreg reads, timeouts without coreutils' timeout
R=${1:-.}; mkdir -p "$R"
check() { echo "CHECK $1 $2 $3 — $4"; }                         # check PASS|FAIL|SKIP COMP "row" detail
tmo() { perl -e 'alarm shift; exec @ARGV' "$@"; }              # tmo SECS cmd...
ior() { tmo 20 ioreg -rxw0 -c "$1" -d1 2>/dev/null; }          # ior CLASS: its properties
prop() { printf '%s\n' "$1" | sed -n "s/.*\"$2\" = \(.*\)/\1/p" | head -1; }   # prop TEXT KEY: the raw value
# earlyboot PRED: the first 5 min of this boot only (log show --last boot over hours of log takes > 90 s: reinicio16 BAR1 FAIL)
earlyboot() { local b; b=$(sysctl -n kern.boottime | sed 's/^{ sec = \([0-9]*\),.*/\1/')
  tmo 90 log show --start "$(date -r $((b - 60)) '+%Y-%m-%d %H:%M:%S')" --end "$(date -r $((b + 300)) '+%Y-%m-%d %H:%M:%S')" --style compact --predicate "$1" 2>/dev/null \
    | grep -v '^Timestamp' | grep -v 'log run noninteractively'; }
lastboot() { tmo 90 log show --last boot --style compact --predicate "$1" 2>/dev/null | grep -v '^Timestamp' | grep -v 'log run noninteractively'; }   # without log's own line, which quotes the predicate
num() { local v; v=$(printf '%s\n' "$1" | grep -oE "\"$2\" ?= ?(0x[0-9a-f]+|[0-9]+)" | head -1 | cut -d= -f2); echo $(( ${v:-0} )); }   # num TEXT KEY (hex ok)
