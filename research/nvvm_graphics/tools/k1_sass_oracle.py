#!/usr/bin/env python3
"""Disassemble the exact K1-31 SASS instruction without executing any GPU code.
No binary or private system shader is redistributed; the four words were logged
by the compiler's rejection diagnostic. No automatic allow-list change.
"""
import pathlib
import struct
import subprocess
import sys
import tempfile

def main():
    if len(sys.argv) != 2:
        raise SystemExit("usage: k1_sass_oracle.py /path/to/nvdisasm")
    tool = sys.argv[1]
    subprocess.run([tool, "--version"], check=True)
    words = (0x04047897, 0x00000020, 0x0fffe0ff, 0x001fe200)
    assert words[0] & 0xfff == 0x897
    with tempfile.TemporaryDirectory() as tmp:
        p = pathlib.Path(tmp) / "k1-31-897.bin"
        p.write_bytes(struct.pack("<4I", *words))
        result = subprocess.run([tool, "-b", "SM120", "-hex", str(p)],
                                check=True, text=True, capture_output=True)
        print(result.stdout)
        if "0x0000002004047897" not in result.stdout.lower():
            raise SystemExit("K1_SASS_ORACLE: captured instruction not present in output")
        print("K1_SASS_ORACLE: captured encoding decoded; review mnemonic before changing opclass")

if __name__ == "__main__":
    main()
