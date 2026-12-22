#!/bin/zsh
# bounded: every step has a time limit; Brave by open -na (not a job of this script); closed by SIGTERM then -9
S=${0:A:h}; P=$HOME/xnu-nvg-work/wt-pb7fix/tools/pestanas/pestanas.py; APP="/Applications/Brave Browser.app"; PORT=9335
LOCK=$HOME/xnu-nvg-work/.gpu-lock
mkdir $LOCK 2>/dev/null || { echo "BUSY $(cat $LOCK/owner)"; exit 1; }; echo "fps-ws $$" > $LOCK/owner
mine() { pgrep -f -- "--user-data-dir=/tmp/brave-fps" }
cerrar() { local p i; p=($(mine)); [[ -z "${p:-}" ]] && return; kill -TERM $p 2>/dev/null
  for i in $(seq 1 80); do [[ -z "$(mine)" ]] && break; sleep 0.1; done; p=($(mine)); [[ -n "${p:-}" ]] && kill -9 $p 2>/dev/null; sleep 1 }
fin() { cerrar; rm -rf /tmp/brave-fps; [[ "$(cat $LOCK/owner 2>/dev/null)" == "fps-ws $$" ]] && rm -rf $LOCK }
trap fin EXIT INT TERM
xid() { /usr/bin/log show --last boot --predicate 'process == "kernel" AND eventMessage CONTAINS "Xid"' 2>/dev/null | grep -c "NVRM.*Xid" }
X0=$(xid); echo "xid0 $X0" > $S/marks.txt
mark() { echo "$1 $(date '+%Y-%m-%d %H:%M:%S')" >> $S/marks.txt }
mark desk_ini; sleep 12; mark desk_fin
for mode in gpu sw; do
  extra=(); [[ $mode == sw ]] && extra=(--disable-gpu)
  rm -rf /tmp/brave-fps
  open -na "$APP" --args --user-data-dir=/tmp/brave-fps --remote-debugging-port=$PORT --no-first-run --no-default-browser-check \
    --disable-features=BraveRewards --window-size=1280,900 $extra about:blank
  sleep 6
  for c in idle scroll newtab; do
    mark ${mode}_${c}_ini; perl -e 'alarm 45; exec @ARGV' python3 -I $S/fps.py $PORT $c $S/$mode-$c.json $P > $S/$mode-$c.out 2>&1; echo "$mode $c rc=$?"; mark ${mode}_${c}_fin
  done
  cerrar
  X1=$(xid); [[ $X1 != $X0 ]] && { echo "STOP Xid $X0 -> $X1"; break; }
done
echo "xid end $(xid)" >> $S/marks.txt
