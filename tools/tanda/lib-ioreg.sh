# shellcheck shell=bash
# helpers for tools/tanda/{10,20,30}-*.sh (sourced): CHECK lines, ioreg reads, timeouts without coreutils' timeout
R=${1:-.}; mkdir -p "$R"
check() { echo "CHECK $1 $2 $3 — $4"; }                         # check PASS|FAIL|SKIP COMP "row" detail
tmo() { perl -e 'alarm shift; exec @ARGV' "$@"; }              # tmo SECS cmd...
ior() { tmo 20 ioreg -rxw0 -c "$1" -d1 2>/dev/null; }          # ior CLASS: its properties
prop() { printf '%s\n' "$1" | sed -n "s/.*\"$2\" = \(.*\)/\1/p" | head -1; }   # prop TEXT KEY: the raw value
# earlyboot PRED: the first 5 min of this boot only (log show --last boot over hours of log takes > 90 s: reinicio16 BAR1 FAIL)
# A PC whose RTC keeps local time stamps the first lines of a boot off by the time zone (27-dic: 5 h before
# kern.boottime): an empty window is looked for again there.
bootwin() { tmo 90 log show --start "$(date -r $(($1 - 60)) '+%Y-%m-%d %H:%M:%S')" --end "$(date -r $(($1 + 300)) '+%Y-%m-%d %H:%M:%S')" --style compact --predicate "$2" 2>/dev/null \
    | grep -v '^Timestamp' | grep -v 'log run noninteractively'; }
earlyboot() { local b z o out; b=$(sysctl -n kern.boottime | sed 's/^{ sec = \([0-9]*\),.*/\1/')
  out=$(bootwin "$b" "$1")
  if [ -z "$out" ]; then
    z=$(date +%z); o=$(( 10#${z:1:2} * 3600 + 10#${z:3:2} * 60 )); [ "${z:0:1}" != - ] || o=$((-o))
    [ $o = 0 ] || out=$(bootwin $((b + o)) "$1")
  fi
  [ -z "$out" ] || printf '%s\n' "$out"; }
lastboot() { tmo 90 log show --last boot --style compact --predicate "$1" 2>/dev/null | grep -v '^Timestamp' | grep -v 'log run noninteractively'; }   # without log's own line, which quotes the predicate
num() { local v; v=$(printf '%s\n' "$1" | grep -oE "\"$2\" ?= ?(0x[0-9a-f]+|[0-9]+)" | head -1 | cut -d= -f2); echo $(( ${v:-0} )); }   # num TEXT KEY (hex ok)
