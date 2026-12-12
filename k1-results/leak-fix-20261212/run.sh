# run.sh NAME SECONDS CMD...: one GPU program, time limit, its RSS every 0.5 s, then the NVGMetal/NVRM log of that window
O=$(cd "$(dirname "$0")" && pwd); n=$1; lim=$2; shift 2
t0=$(date '+%Y-%m-%d %H:%M:%S'); /usr/bin/time -l "$@" > $O/$n.txt 2>&1 & p=$!
: > $O/$n.rss; i=0
while kill -0 $p 2>/dev/null; do c=$(pgrep -P $p | head -1); [ -n "$c" ] && echo "$(date +%T) $(ps -o rss= -p $c)" >> $O/$n.rss
  i=$((i+1)); [ $i -gt $((lim*2)) ] && { echo TIMEOUT >> $O/$n.txt; [ -n "$c" ] && kill $c; break; }; sleep 0.5; done
wait $p; echo "rc=$?" >> $O/$n.txt; sync; sleep 1
/usr/bin/log show --start "$t0" --style compact --predicate 'eventMessage CONTAINS "NVGMetal: presentation" OR (process == "kernel" AND eventMessage CONTAINS "NVRM")' 2>/dev/null > $O/$n.log
echo "== $n $(tail -1 $O/$n.txt) xid=$(grep -c Xid $O/$n.log) asserts=$(grep -c 'Assert' $O/$n.log) directo=$(grep -c 'without CPU copies' $O/$n.log) rss: $(head -3 $O/$n.rss | tail -1) -> $(tail -1 $O/$n.rss)"
