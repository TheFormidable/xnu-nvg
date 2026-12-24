#!/bin/bash
# Each kind of damage ramhash looks for, made on purpose in a random block, has to be found where it was made.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
libs=-lcrypto; [ "$(uname)" = Darwin ] && libs=
${CC:-cc} -O2 -Wall -Wextra -o "$t/ramhash" "$here/ramhash.c" $libs
python3 - "$t" <<'P'
import hashlib, os, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
t = sys.argv[1]; os.chdir(t); off = 32768
good = os.urandom(16384)
open(t + "/f", "wb").write(os.urandom(off) + good + os.urandom(100))
open(t + "/other", "wb").write(os.urandom(off + 16384))
def run(b, first=None):
    a = [t + "/ramhash", hashlib.sha256(first or good).hexdigest(), hashlib.sha256(b).hexdigest(), str(off), t + "/nofile", t + "/other", t + "/f"]
    p = subprocess.run(a, capture_output=True, text=True); return p.returncode, p.stdout
def edit(at, new):
    b = bytearray(good); b[at:at + len(new)] = new; return bytes(b)
cases = [
    ("bit", edit(9001, bytes([good[9001] ^ 16])), 0, "UN SOLO BIT, byte 9001 "),
    ("zero page", edit(4096, bytes(4096)), 0, "tramo de 4096 bytes; ENCONTRADO: TRAMO RELLENO, byte 4096 "),
    ("page copy", edit(8192, good[:4096]), 0, "TRAMO COPIADO DE OTRO, byte 8192 "),
    ("zero run", edit(5008, bytes(3 * 16)), 0, "tramo de 48 bytes; ENCONTRADO: TRAMO RELLENO, byte 5008 "),
    ("counter", edit(12292, (777).to_bytes(4, "little")), 0, "CONTADOR ESCRITO, byte 12292 "),
    ("two bits", edit(40, bytes([good[40] ^ 1]) + good[41:47] + bytes([good[47] ^ 128])), 0, "DOS BITS DE UNA PALABRA, byte 40 "),
]
for (name, b, rc, text), r in zip(cases, ThreadPoolExecutor().map(lambda c: run(c[1]), cases)):
    assert r[0] == rc and text in r[1], (name, r); print("ok", name)
r = run(good, os.urandom(16384)); assert r[0] == 0 and "AHORA MISMO EN RAM" in r[1], r; print("ok bad block still there")
r = run(os.urandom(16384), os.urandom(16384)); assert r[0] == 2, r; print("ok no good block")
P
echo "ramhash: PASS"
