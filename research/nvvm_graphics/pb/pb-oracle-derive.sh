#!/bin/bash
# research/nvvm_graphics/pb/pb-oracle-derive.sh TAG (pb-gkey-run.sh --oracle-derive TAG): on the Mac, what the cloud
# needs from a pb-oracle-run.sh run, as small text, without moving the driver's binaries off the machine:
#   derived/rules.txt     derive_resolved.py --no-lower --c-rules over hook-o1 (every model; "#layout" lines per model)
#   derived/derive.log    its report (open rules, layouts per model)
#   derived/states.txt    tools/s3_states.py over o1's exports (state words that differ from nvg_s3's built-in ones)
#   derived/layout-*.txt  one of each distinct Lower layout dump (named by its first compile), map.txt: compile -> file
# packed as runs/TAG/derived.tar.xz and its base64 runs/TAG/derived.b64 (the text to bring to the cloud). No GPU.
set -euo pipefail
X=$(cd "$(dirname "$0")/../../.." && pwd)
RA=$X/research/nvvm_graphics
T=${1:?tag}; D=$RA/pb/runs/$T; O=$D/derived
[ -d "$D/o1" ] || { echo "pb-oracle-derive.sh: no $D/o1 (pb-oracle-run.sh)"; exit 2; }
rm -rf "$O"; mkdir -p "$O"
HK=0; [ -d "$D/hook-o1" ] && HK=1   # a --sweep run has no hook capture: states only
[ $HK = 0 ] || python3 "$RA/tools/derive_resolved.py" --no-lower "$D/hook-o1" "$D/hook-o1" --c-rules "$O/rules.txt" > "$O/derive.log" 2>&1 \
  || { echo "DERIVE FAIL derive_resolved.py"; tail -5 "$O/derive.log"; exit 3; }
python3 "$RA/tools/s3_states.py" "$D/o1" "$O/states.txt" > /dev/null || { echo "DERIVE FAIL s3_states.py"; exit 3; }
: > "$O/map.txt"
for f in $([ $HK = 1 ] && ls "$D"/hook-o1/*.lower.txt); do
  n=$(basename "$f" .lower.txt); h=$(shasum -a256 "$f" | cut -c1-16)
  [ -f "$O/layout-$h.name" ] || { cp "$f" "$O/layout-$n.txt"; echo "$n" > "$O/layout-$h.name"; }
  echo "$n $h layout-$(cat "$O/layout-$h.name").txt" >> "$O/map.txt"
done
rm -f "$O"/layout-*.name
[ $HK = 0 ] || { head -1 "$O/derive.log"; grep -c '^[0-9a-f]' "$O/rules.txt" | sed 's/^/rules /'; grep '^#layout' "$O/rules.txt"; }
cat "$O/map.txt"; cat "$O/states.txt"
tar -C "$D" -cJf "$D/derived.tar.xz" derived
base64 < "$D/derived.tar.xz" > "$D/derived.b64"
echo "DERIVE PASS derived.tar.xz $(wc -c < "$D/derived.tar.xz" | tr -d ' ') bytes $(shasum -a256 "$D/derived.tar.xz" | cut -c1-16), derived.b64 $(wc -c < "$D/derived.b64" | tr -d ' ') chars"
