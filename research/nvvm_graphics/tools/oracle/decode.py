#!/usr/bin/env python3
"""Names the instruction words of words.txt (one 128-bit SM120 instruction per line, four hex words) with NVIDIA's own
nvdisasm. One word per line is disassembled alone, so an unknown encoding fails by itself. Nothing is allow-listed here:
the names go into native/inproc/nvg_s3_opclass.h by hand, from the printed log."""
import pathlib
import struct
import subprocess
import sys
import tempfile

tool = sys.argv[1]
subprocess.run([tool, "--version"], check=True)
out = []
with tempfile.TemporaryDirectory() as tmp:
    p = pathlib.Path(tmp) / "w.bin"
    for line in pathlib.Path(__file__).with_name("words.txt").read_text().split("\n"):
        if not line.strip():
            continue
        words = [int(x, 16) for x in line.split()]
        p.write_bytes(struct.pack("<4I", *words))
        r = subprocess.run([tool, "-b", "SM120", "-hex", str(p)], text=True, capture_output=True)
        text = " ".join(s.strip() for s in r.stdout.splitlines() if "/* 0x" in s) or r.stderr.strip()[:200]
        out.append("op=0x%03x %s" % (words[0] & 0xfff, text))
print("\n".join(out))
# annotations are readable without a token (the job log is not); each message is cut at 4 KiB, at most 10 a step
short = [x.split(";  /*")[0].replace("/*0000*/", "").replace("%", "%25") for x in out]
for n in range(0, len(short), 30):
    print("::notice title=sass-names-%d::%s" % (n // 30, "%0A".join(" ".join(x.split()) for x in short[n:n + 30])))
