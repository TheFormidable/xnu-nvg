#!/usr/bin/env python3
"""Compares dump_headers' element list for an IVF clip (AV1 or VP9) with FFmpeg's trace_headers.
usage: cmp_ivf.py av1|vp9 FILE DUMP_BINARY   (exit 0 when every frame header matches element for element, bits included)"""
import re, subprocess, sys
codec, path, dump = sys.argv[1:4]
ours, cur = [], None
for line in subprocess.run([dump, codec, path], capture_output=True, text=True).stdout.splitlines():
    if line.startswith("NAL "):
        cur = []; ours.append(cur)
    elif line.startswith("ERROR"):
        print("dump:", line); sys.exit(1)
    else:
        nm, v, b = line.rsplit(" ", 2); cur.append((nm, int(v), int(b)))
out = subprocess.run(["ffmpeg", "-hide_banner", "-i", path, "-c", "copy", "-bsf:v", "trace_headers", "-f", "null", "-"],
                     capture_output=True, text=True).stderr.splitlines()
rx = re.compile(r"\] (\d+)\s+(\S+)\s+([01]*)\s+=\s+(-?\d+)\s*$")
sect = re.compile(r"\] (Frame|Frame Header|Sequence Header|Temporal Delimiter|Tile Group|Padding|Metadata|Tile List|OBU header|Extradata|Packet)")
theirs, started, cur, kind = [], False, None, None
for l in out:
    if "Packet:" in l: started = True
    if not started: continue
    m = sect.search(l)
    if m and not rx.search(l):
        kind = m.group(1)
        if kind in ("Frame", "Frame Header", "Sequence Header", "Tile Group"):
            cur = [kind, []]; theirs.append(cur)
        elif kind != "OBU header": cur = None
        continue
    m = rx.search(l)
    if not m or cur is None: continue
    cur[1].append((m.group(2), int(m.group(4)), len(m.group(3))))
def clean(items):
    r = []
    for n, v, b in items:
        if n.startswith(("trailing_", "zero_bit", "byte_alignment", "obu_", "reserved_", "tile_start_and_end", "tg_start", "tg_end")) and n not in ("reserved_zero",): continue
        if n in ("tile_cols_log2",) and b == 0: continue
        r.append((n, v, b))
    return r
if codec == "av1":
    # one dump record per temporal unit; flatten FFmpeg's sequence/frame headers of the same packet the same way
    sel = [x for x in theirs if x[0] in ("Sequence Header", "Frame Header", "Frame")]
    flat_t = [e for x in sel for e in clean(x[1])]
    flat_o = [e for rec in ours for e in clean(rec)]
    A, B = flat_o, flat_t
    k = min(len(A), len(B))
    bad = 0
    for j in range(k):
        if A[j] != B[j]:
            print(f"element {j}: ours {A[j]} ffmpeg {B[j]}  (context ours {A[max(0,j-2):j]})"); bad = 1; break
    if len(A) != len(B) and not bad:
        print(f"lengths ours {len(A)} ffmpeg {len(B)}"); bad = 1
    print(f"{codec}: {len(A)} elements compared, {'FAIL' if bad else 'PASS'}")
    sys.exit(bad)
sel = [x for x in theirs if x[0] == "Frame"]
bad = 0
if len(sel) != len(ours): print(f"frame count differs: ffmpeg {len(sel)} ours {len(ours)}"); bad += 1
for i, (a, b) in enumerate(zip(ours, sel)):
    A, B = clean(a), clean(b[1])
    # FFmpeg's parser keeps going where ours stops (header_size_in_bytes ends the uncompressed header): compare ours as a prefix
    if A != B[:len(A)] or len(A) < len(B) - 1:
        bad += 1
        for j in range(min(len(A), len(B))):
            if A[j] != B[j]: print(f"frame #{i}: element {j}: ours {A[j]} ffmpeg {B[j]}"); break
        else: print(f"frame #{i}: lengths ours {len(A)} ffmpeg {len(B)}")
        if bad > 5: break
print(f"{codec}: {len(ours)} frames compared, {sum(len(x) for x in ours)} elements, {'FAIL' if bad else 'PASS'}")
sys.exit(1 if bad else 0)
