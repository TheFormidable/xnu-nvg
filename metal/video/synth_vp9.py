#!/usr/bin/env python3
"""Builds a VP9 IVF that exercises what FFmpeg's encoders do not emit here: packets that carry several frames behind a superframe index
and one-byte show_existing_frame packets. Every frame of the source clip is shown, so the expected number of output frames is the source's
count plus one per show_existing packet. usage: synth_vp9.py SRC.ivf OUT.ivf   (prints the expected output frame count)"""
import struct, sys
src, out = sys.argv[1:3]
d = open(src, "rb").read()
hl = struct.unpack_from("<H", d, 6)[0]
frames, o = [], hl
while o + 12 <= len(d):
    n = struct.unpack_from("<I", d, o)[0]; frames.append(d[o + 12:o + 12 + n]); o += 12 + n
def superframe(fs):
    mag = 3                                        # 4-byte sizes
    marker = 0xc0 | (mag << 3) | (len(fs) - 1)
    idx = bytes([marker]) + b"".join(struct.pack("<I", len(f)) for f in fs) + bytes([marker])
    return b"".join(fs) + idx
pk, shown, i = [frames[0]], 1, 1
while i < len(frames):
    if i % 7 == 0 and i + 1 < len(frames):
        pk.append(superframe([frames[i], frames[i + 1]])); shown += 2; i += 2
    else:
        pk.append(frames[i]); shown += 1; i += 1
    if len(pk) % 5 == 0:
        pk.append(bytes([0x88])); shown += 1        # show_existing_frame, frame_to_show_map_idx 0
hdr = bytearray(d[:hl])
with open(out, "wb") as f:
    f.write(hdr)
    for k, p in enumerate(pk): f.write(struct.pack("<IQ", len(p), k) + p)
print(shown)
