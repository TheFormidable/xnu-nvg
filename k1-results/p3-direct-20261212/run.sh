# run.sh NAME [VAR=VALUE...]: one pass of nvgmetal_present, with a time limit and the log of its own pid
P=/Users/ike/xnu-nvg/build/nvgmetal-p3d; O=$(cd "$(dirname "$0")" && pwd); n=$1; shift
t0=$(date '+%Y-%m-%d %H:%M:%S')
env "$@" $P/nvgmetal_present $P/install/NVGMetal.bundle --frames 120 > $O/$n.txt 2>&1 & p=$!
( sleep 90; kill $p 2>/dev/null ) & w=$!
wait $p; echo "rc=$? pid=$p" | tee -a $O/$n.txt; kill $w 2>/dev/null
sync; sleep 2
/usr/bin/log show --start "$t0" --style compact --predicate "process == \"nvgmetal_present\" OR (process == \"kernel\" AND (eventMessage CONTAINS \"NVRM\" OR eventMessage CONTAINS \"Xid\"))" 2>/dev/null > $O/$n.log
tail -12 $O/$n.txt; grep -cE 'FAIL' $O/$n.txt; grep -E 'CPU route|without CPU copies|could not be|Xid|NVRM.*(fail|Assert)' $O/$n.log | cut -c1-260 | head -14
