#!/usr/bin/env python3
"""pb17 blobs. pb16: w2 (raw blocks, no tail) crashed pipeline creation in 2 of 10 processes; z1 (compressed, no tail)
and t (raw, x1's GLVC tail) in none of 10. Is it what follows the state block? Twenty processes each, interleaved:
  r10-r29  w2 as is
  q0-q19   w2's inner bytes with 4096 zero bytes after the state block (tail words still 0), raw blocks
usage: make_q.py   (needs zstandard)"""
import os, shutil, struct, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools'))
import pb_blob  # noqa: E402
from make_r import raw_frame  # noqa: E402

os.chdir(os.path.dirname(os.path.abspath(__file__)))
inner = pb_blob.inflate(open('w2.bin', 'rb').read())
p = raw_frame(inner + bytes(4096))
for i in range(20):
    shutil.copy('w2.bin', f'r{i + 10}.bin'); shutil.copy('x1.key', f'r{i + 10}.key')
    open(f'q{i}.bin', 'wb').write(p); shutil.copy('x1.key', f'q{i}.key')
