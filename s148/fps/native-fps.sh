#!/bin/bash
# s148/fps/native-fps.sh TAG APP [WARMUP_S] [SECONDS] : native FPS of a Metal app (column "Nativo" of
# s148/ngx/juegos-medicion.md). No DLSS, no FG, no plugin variable: the app as the boot's Metal driver runs it.
#
# Frame times come from Apple's Metal Performance HUD log (MTL_HUD_ENABLED=1, MTL_HUD_LOG_ENABLED=1): about once a
# second a "metal-HUD: <first frame>,<gpu mem>,<proc mem>,<present interval>,<gpu time>,..." line in the system log,
# one present-interval/GPU-time pair per frame. MTL_HUD_REPORT_URL keeps the HUD's own report next to the run.
# The variables reach only this launch (open --env); no global default is written. Nothing is installed, no sudo.
#
# Guard as in every round: WindowServer's PID and start time, and kernel Xid/assert lines, before and after; any change
# is exit 10 whatever the numbers say. The app is asked to quit at the end (AppleScript quit, not kill).
# Results: s148/fps/runs/TAG/{env.txt,hud.log,summary.txt,report*}.
set -u
X=$(cd "$(dirname "$0")/../.." && pwd)
T=${1:?tag}; APP=${2:?app name or path}; W=${3:-30}; S=${4:-60}
D=$X/s148/fps/runs/$T
[ -e "$D" ] && { echo "native-fps.sh: $D exists"; exit 2; }
mkdir -p "$D" || exit 2

ws() { pid=$(pgrep -x WindowServer | head -1); echo "$pid $(ps -o lstart= -p "$pid" 2>/dev/null)"; }
xids() {
  log show --last boot --style compact --predicate 'eventMessage CONTAINS "Xid" OR eventMessage CONTAINS "assert"' 2>/dev/null |
    grep -E 'Xid|assert' | grep -vc 'log run noninteractively' || true
}
w0=$(ws); x0=$(xids)
{ echo "date $(date)"; echo "bootargs $(sysctl -n kern.bootargs)"; echo "commit $(git -C "$X" rev-parse HEAD)"
  echo "app $APP warmup $W seconds $S"; echo "windowserver before: $w0"; echo "xid/assert lines before: $x0"
  echo "--- metal"; system_profiler SPDisplaysDataType 2>/dev/null | grep -E 'Chipset|Metal|Resolution|VRAM' | head -8
  echo "--- gpu kexts"; kmutil showloaded --list-only 2>/dev/null | grep -E 'NVRM|NVAccel|NVG|xnu-nvg' | awk '{print $6, $7}'
} > "$D/env.txt"

log stream --style compact --predicate 'eventMessage CONTAINS "metal-HUD:"' > "$D/hud.log" 2>&1 &
lp=$!
sleep 1
open -n -a "$APP" --env MTL_HUD_ENABLED=1 --env MTL_HUD_LOG_ENABLED=1 --env MTL_HUD_REPORT_URL="$D/report" \
  || { kill "$lp"; echo "native-fps.sh: could not open $APP"; exit 2; }
sleep $((W + S))
name=$(basename "$APP" .app)
osascript -e "tell application \"$name\" to quit" >/dev/null 2>&1
sleep 3
kill "$lp" 2>/dev/null; wait "$lp" 2>/dev/null

w1=$(ws); x1=$(xids)
{ echo "windowserver after: $w1"; echo "xid/assert lines after: $x1"; } >> "$D/env.txt"
python3 - "$D/hud.log" "$W" > "$D/summary.txt" <<'PY'
import sys, statistics
path, warm = sys.argv[1], int(sys.argv[2])
lines = [l.split('metal-HUD:', 1)[1].strip() for l in open(path, errors='replace') if 'metal-HUD:' in l]
iv, gpu = [], []
for n, l in enumerate(lines):
    if n < warm:            # one line a second: the first WARMUP lines are the warm-up
        continue
    f = [x for x in l.split(',') if x.strip()]
    try:
        v = [float(x) for x in f[3:]]
    except ValueError:
        continue
    iv += v[0::2]; gpu += v[1::2]
print('hud lines %d used %d frames %d' % (len(lines), max(0, len(lines) - warm), len(iv)))
if not iv:
    print('NO FRAMES: the HUD log is empty (the app may ignore the variables, or does not render with Metal)')
    sys.exit(0)
ms = statistics.median(iv) > 1.0   # the documentation gives no unit; milliseconds if the median is above 1
scale = 1.0 if ms else 1000.0
t = sorted(x * scale for x in iv)
pct = lambda p: t[min(len(t) - 1, int(p / 100.0 * len(t)))]
mean = sum(t) / len(t)
print('unit assumed %s' % ('ms' if ms else 's'))
print('frame time ms: mean %.3f p50 %.3f p99 %.3f p99.9 %.3f max %.3f' % (mean, pct(50), pct(99), pct(99.9), t[-1]))
slow = t[-max(1, len(t) // 100):]   # the slowest 1 % of frames
print('FPS: mean %.1f  1%% low (1000/p99) %.1f  0.1%% low (1000/p99.9) %.1f' % (1000.0 / mean, 1000.0 / pct(99), 1000.0 / pct(99.9)))
print('low1_mean: slowest 1%% of frame intervals, mean %.3f ms = %.1f FPS (MetalTest frame_interval_ms definition)' % (sum(slow) / len(slow), 1000.0 * len(slow) / sum(slow)))
if gpu:
    g = sorted(x * scale for x in gpu)
    print('gpu time ms: mean %.3f p99 %.3f' % (sum(g) / len(g), g[min(len(g) - 1, int(0.99 * len(g)))]))
PY
cat "$D/summary.txt"
echo "WindowServer before: $w0"; echo "WindowServer after:  $w1"; echo "xid/assert lines $x0 -> $x1"
guard=0
[ "$w0" = "$w1" ] || { echo "GUARD FAIL: WINDOWSERVER CHANGED"; guard=1; }
[ "$x0" = "$x1" ] || { echo "GUARD FAIL: Xid/assert lines $x0 -> $x1"; guard=1; }
[ $guard = 1 ] && { echo "guard 10" >> "$D/env.txt"; exit 10; }
exit 0
