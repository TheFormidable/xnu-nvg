#!/usr/bin/env python3
"""Compares dump_headers' element list with FFmpeg's trace_headers on the same Annex B file.
usage: cmp_trace.py CODEC FILE DUMP_BINARY   (exit 0 when every parsed NAL matches element for element, bits included)"""
import re, subprocess, sys
codec, path, dump = sys.argv[1:4]
ours, cur = [], None
for line in subprocess.run([dump, codec, path], capture_output=True, text=True).stdout.splitlines():
    if line.startswith("NAL "):
        cur = [int(line.split()[1]), []]; ours.append(cur)
    elif line.startswith("ERROR"):
        print("dump:", line); sys.exit(1)
    else:
        nm, v, b = line.rsplit(" ", 2); cur[1].append((nm, int(v), int(b)))
out = subprocess.run(["ffmpeg", "-hide_banner", "-i", path, "-c", "copy", "-bsf:v", "trace_headers", "-f", "null", "-"],
                     capture_output=True, text=True).stderr.splitlines()
rx = re.compile(r"\] (\d+)\s+(\S+)\s+([01]+)\s+=\s+(-?\d+)\s*$")
theirs, started, cur = [], False, None
for l in out:
    if "Packet:" in l: started = True
    if not started: continue
    m = rx.search(l)
    if not m: continue
    nm, bits, v = m.group(2), m.group(3), int(m.group(4))
    if nm == "forbidden_zero_bit":
        cur = [[], []]; theirs.append(cur)
    if cur is None: continue
    cur[1].append((nm, v, len(bits)))
hv = codec == "hevc"
def key(items):
    if hv: return (items[1][3][1] if False else None)
want = {"h264": {7, 8, 1, 5}}
def nal_type(items):
    d = {n: v for n, v, _ in items[:4]}
    return d.get("nal_unit_type")
sel = [x for x in theirs if nal_type(x[1]) is not None]
if codec == "h264":
    sel = [x for x in sel if nal_type(x[1]) in (7, 8, 1, 5)]
else:
    sel = [x for x in sel if nal_type(x[1]) in (32, 33, 34) or nal_type(x[1]) < 22]
    hv = True
PTL_KEEP = {"general_profile_space", "general_tier_flag", "general_profile_idc", "general_progressive_source_flag", "general_interlaced_source_flag",
            "general_non_packed_constraint_flag", "general_frame_only_constraint_flag", "general_level_idc"}
def clean(items):
    r = []
    for n, v, b in items:
        if n.startswith("alignment_bit") or n.startswith("byte_alignment"): continue
        if (n.startswith("general_") and n not in PTL_KEEP) or (n.startswith("sub_layer_") and not n.startswith(("sub_layer_profile_present_flag", "sub_layer_level_present_flag"))): continue
        if n.startswith("rbsp_") or n.startswith("slice_segment_data") or n in ("cabac_zero_word",): continue
        r.append((n, v, b))
    return r
bad = 0
if len(sel) != len(ours):
    print(f"NAL count differs: ffmpeg {len(sel)} ours {len(ours)}"); bad += 1
for i, (a, b) in enumerate(zip(ours, sel)):
    A, B = a[1], clean(b[1])
    # FFmpeg stops a slice at the end of the header; we may parse more or fewer trailing elements: compare the common prefix
    # and require ours to be complete for parameter sets
    k = min(len(A), len(B))
    if A[:k] != B[:k] or (a[0] in (7, 8, 32, 33, 34) and len(A) != len(B)):
        bad += 1
        for j in range(k):
            if A[j] != B[j]:
                print(f"NAL #{i} type {a[0]}: element {j}: ours {A[j]} ffmpeg {B[j]}"); break
        else:
            print(f"NAL #{i} type {a[0]}: lengths ours {len(A)} ffmpeg {len(B)}")
        if bad > 5: break
print(f"{codec}: {len(ours)} NALs compared, {sum(len(x[1]) for x in ours)} elements, {'FAIL' if bad else 'PASS'}")
sys.exit(1 if bad else 0)
