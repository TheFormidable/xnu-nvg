#!/bin/bash
S=/private/tmp/claude-501/s/479479470580/scratchpad/bis
one() { tag=$1; var=$2
  old=$(pgrep -x ControlCenter | head -1); t0=$(date '+%Y-%m-%d %H:%M:%S'); killall ControlCenter; 
  perl -e 'select undef,undef,undef,12'
  new=$(pgrep -x ControlCenter | head -1); got="-"
  [ -n "$var" ] && got=$(ps eww -p "$new" | grep -o "$var" | head -1)
  /usr/bin/log show --start "$t0" --predicate '(process == "ControlCenter" AND eventMessage CONTAINS "NVGMetal") OR (process == "kernel" AND eventMessage CONTAINS "NVRM: Xid")' --info --style compact 2>/dev/null | grep -E 'NVRM: Xid|NVGMetal:' | grep -v -E 'facade|caps:' > $S/$tag.log
  echo "$tag pid $old->$new env=${got:-NO LLEGA} xid=$(grep -c 'NVRM: Xid' $S/$tag.log) miss=$(grep -c FailOnBinaryArchiveMiss $S/$tag.log) nofrag=$(grep -c 'without a fragment' $S/$tag.log) draws=$(grep -c drawIndexed $S/$tag.log) nvg=$(wc -l < $S/$tag.log | tr -d ' ')"; }
for i in 1 2 3; do one base-$i ""; done
for v in NVG_TESSELLATION=0 NVG_TEXEL_BUFFER=0 NVG_DONE_SPIN_US=0; do
  launchctl setenv ${v%=*} ${v#*=}
  for i in 1 2 3; do one ${v%=*}-$i "$v"; done
  launchctl unsetenv ${v%=*}
done
for k in NVG_TESSELLATION NVG_TEXEL_BUFFER NVG_DONE_SPIN_US; do launchctl unsetenv $k; echo "$k='$(launchctl getenv $k)'"; done
echo "ControlCenter pid $(pgrep -x ControlCenter) WindowServer $(pgrep -x WindowServer)"
