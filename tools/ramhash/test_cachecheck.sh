#!/bin/bash
# Two small signed caches (4 and 16 KiB pages): clean, then with a stray write in each.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT
libs=-lcrypto; [ "$(uname)" = Darwin ] && libs=
${CC:-cc} -O2 -Wall -Wextra -o "$t/cachecheck" "$here/cachecheck.c" $libs
cd "$t"
python3 - <<'P'
import hashlib, os, struct, subprocess
def cache(name, shift, npages, tail):
    page = 1 << shift; limit = npages * page - tail; sig = (limit + 15) & ~15
    d = bytearray(os.urandom(limit)); size = 20 + 96 + 32 * npages
    d[:16] = b"dyld_v1 x86_64h\0"; d[0x28:0x38] = struct.pack("<QQ", sig, size)
    hashes = b"".join(hashlib.sha256(d[i:i + page]).digest() for i in range(0, limit, page))
    cd = struct.pack(">9I4B4IQ", 0xfade0c02, 96 + len(hashes), 0x20400, 0, 96, 88, 0, npages, 0, 32, 2, 0, shift,
                     0, 0, 0, 0, limit).ljust(96, b"\0") + hashes
    open(name, "wb").write(bytes(d).ljust(sig, b"\0") + struct.pack(">5I", 0xfade0cc0, size, 1, 0, 20) + cd)
def run(*f):
    p = subprocess.run(["./cachecheck", *f], capture_output=True, text=True); return p.returncode, p.stdout + p.stderr
cache("a", 12, 40, 100); cache("b", 14, 9, 0); cache("clean", 14, 5, 0)
r = run("a", "b"); assert r[0] == 0 and "comprobadas: 49, MAL: 0" in r[1], r; print("ok clean caches")
for name, at in (("a", 7 * 4096 + 5), ("b", 3 * 16384 + 9000)):
    with open(name, "r+b") as f: f.seek(at); f.write(b"\x12\x34\x56\x78" * 4)
r = run("a", "b"); assert r[0] == 1 and "MAL: 2" in r[1], r
assert os.path.getsize("mala-a-%x.bin" % (7 * 4096)) == 4096 and os.path.getsize("mala-b-%x.bin" % (3 * 16384)) == 16384
print("ok damage found and saved")
open("c", "wb").write(b"x" * 9000); r = run("c"); assert r[0] == 2, r; print("ok not a cache")
P
# the watcher: it stops at the damage and keeps the page; clean passes end well
mkdir w; cp a w/dirty
RAMHASH_DIR=$t/o RAMHASH_FILES="$t/w/dirty" "$here/vigilar.sh" 0 1 > v.txt && { echo "vigilar did not stop"; exit 1; }
grep -q "^MAL: entre (ninguna) y " v.txt && ls "$t"/o/vigilar-*/mala-dirty-7000.bin > /dev/null && echo "ok watcher stops at damage"
RAMHASH_DIR=$t/p RAMHASH_FILES="$t/clean $t/x.map" "$here/vigilar.sh" 0 2 > v.txt && [ "$(grep -c "MAL: 0" v.txt)" = 2 ] && echo "ok watcher clean"
echo "cachecheck: PASS"
