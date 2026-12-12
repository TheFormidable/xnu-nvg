#!/bin/bash
# one killall of ControlCenter per case: bis.sh <case> [labels...]
S=/private/tmp/claude-501/s/479479470580/scratchpad/sk; cd $S; F=/tmp/nvgmetal-skip-pipelines
n=$1; shift
if [ $# -gt 0 ]; then printf 'ControlCenter %s\n' "$@" > $F; else rm -f $F; fi
start=$(date '+%Y-%m-%d %H:%M:%S'); killall ControlCenter; /bin/sleep 12
pid=$(pgrep -x ControlCenter)
/usr/bin/log show --start "$start" --style compact --predicate '(process == "ControlCenter" AND eventMessage CONTAINS "NVGMetal") OR (process == "kernel" AND eventMessage CONTAINS "NVRM: Xid")' 2>/dev/null | grep -E 'NVGMetal|NVRM: Xid' | grep -vE 'facade|claim|caps:' > $n.log
echo "$n pid=$pid xid=$(grep -c 'NVRM: Xid.*name=ControlCenter' $n.log) other_xid=$(grep 'NVRM: Xid' $n.log | grep -vc ControlCenter) draws=$(grep -c drawIndexed $n.log) skipped=$(grep -c placeholder $n.log) leftout=[$(grep -oE 'pipeline [a-z_]+: its draws' $n.log | awk '{print $2}' | tr -d : | sort -u | tr '\n' ' ')] used=[$(grep drawIndexed $n.log | grep -oE 'pipeline [a-z_]+' | awk '{print $2}' | sort | uniq -c | tr '\n' ' ')]"
