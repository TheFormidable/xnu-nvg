cd /private/tmp/claude-501/s/479479470580/scratchpad/io
B=$HOME/xnu-nvg/build/nvgmetal-linz/install/NVGMetal.bundle
for c in "surf d32s8 state" "surf d32s8 nostate" "surf d32 nostate" "surf none nostate tex2" "tex none nostate surf2" "surf none nostate surf2" "surf none nostate resolve" "surf d32s8 state resolve" "tex d32s8 state" "surf none nostate"; do
  DYLD_INSERT_LIBRARIES=../h/libins.dylib NVG_MT_BUNDLE=$B ./io3 $c > o.txt 2>/dev/null & P=$!; wait $P; rc=$?; /bin/sleep 2
  echo "$c: $(grep -E '^(tex|surf)' o.txt | grep -oE '(HANG )?status .*') | rc=$rc xid=$(/usr/bin/log show --last 15s --style compact --predicate 'process == "kernel" AND eventMessage CONTAINS "NVRM: Xid"' 2>/dev/null | grep "pid=$P," | grep -oE 'ErrorCode [0-9a-f]+' | tr '\n' ' ')"
done
