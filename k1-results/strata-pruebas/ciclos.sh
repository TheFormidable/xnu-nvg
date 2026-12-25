S=/private/tmp/claude-501/s/609274332029/scratchpad/sp; A=$HOME/xnu-nvg-work/wt-strata/app/desktop/src-tauri/target/release/bundle/macos/Strata.app
quit(){ p=$(pgrep -x strata-desktop); [ -n "$p" ] && kill $p; sleep 6; p=$(pgrep -x strata-desktop); [ -n "$p" ] && kill -9 $p; sleep 4; }
for i in 1 2 3 4 5; do
  quit; t=$(date '+%T'); open $A; sleep 4; sh $S/foto.sh $1-abrir$i-4s; sleep 16; sh $S/foto.sh $1-abrir$i-20s
  open -a Finder; sleep 3; open $A; sleep 3; sh $S/foto.sh $1-abrir$i-vuelta
  echo "$1 abrir$i desde $t pid $(pgrep -x strata-desktop) motor $(pgrep -f 'local-cuda/strata --serve' | tr '\n' ' ')" >> $S/pasos.txt
done
