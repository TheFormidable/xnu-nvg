cd /private/tmp/claude-501/s/479479470580/scratchpad/io
for c in "tex d32s8 nostate" "tex d32s8 state" "surf d32s8 state" "surf d32s8 nostate" "tex d32 nostate" "surf d32 nostate" "tex none nostate"; do
  ./io2 $c > o.txt 2>/dev/null & P=$!; wait $P; rc=$?; /bin/sleep 2
  echo "$(grep -E '^(tex|surf)' o.txt) | rc=$rc xid=$(/usr/bin/log show --last 15s --style compact --predicate 'process == "kernel" AND eventMessage CONTAINS "NVRM: Xid"' 2>/dev/null | grep "pid=$P," | grep -oE 'ErrorCode [0-9a-f]+' | tr '\n' ' ')"
done
