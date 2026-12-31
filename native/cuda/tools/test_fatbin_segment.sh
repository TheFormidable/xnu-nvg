#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Host test of bin/nvg-fatbin-segment (nvg_fatbin_segment.c): on a Mach-O object as clang writes it for CUDA, the device
# image changes segment and nothing else does. Needs a clang that writes Mach-O (any of LLVM's or Apple's does), and no
# macOS SDK. On GitHub's Mac it also links the object with Apple's ld, with an image larger than the chain of pointers
# reaches: 600 MB of files that a setup on somebody's Mac does without.
set -uo pipefail
H=$(cd "$(dirname "$0")" && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT; fails=0; n=0
t() { n=$((n + 1)); if "${@:2}"; then :; else fails=$((fails + 1)); echo "FAIL $1"; fi; }
if [ "$(uname -s)" = Darwin ]; then C=(xcrun --sdk macosx clang -arch x86_64); K=("${C[@]}"); else C=("${CC:-cc}"); K=("${CLANG:-clang}" --target=x86_64-apple-macosx15); fi
"${K[@]}" --version >/dev/null 2>&1 || { echo "FATBIN_SEGMENT SKIP: no clang"; exit 0; }
"${C[@]}" -std=c11 -O2 -Wall -Wextra -Werror "$H/nvg_fatbin_segment.c" -o "$T/seg" || exit 1
# what clang writes for CUDA: the image, and next to it the pointer the program registers it by
printf '%s\n' '__attribute__((section("__NV_CUDA,__nv_fatbin"), used)) static const char image[SIZE] = {1};' \
  '__attribute__((section("__NV_CUDA,__fatbin"), used)) static const void *pointer = image;' 'const void *get(void) { return pointer; }' > "$T/k.c"
"${K[@]}" -DSIZE=4096 -c "$T/k.c" -o "$T/k.o" || exit 1
cp "$T/k.o" "$T/before.o"
sections() { python3 -I -c '
import struct, sys
b = open(sys.argv[1], "rb").read(); ncmds = struct.unpack_from("<I", b, 16)[0]; p = 32
for _ in range(ncmds):
    cmd, size = struct.unpack_from("<II", b, p)
    if cmd == 0x19:
        for s in range(struct.unpack_from("<I", b, p + 64)[0]):
            q = p + 72 + 80 * s; name = lambda o: b[o:o + 16].rstrip(b"\0").decode()
            if name(q + 16).startswith("__NV"): print(name(q + 16) + "," + name(q))
    p += size' "$1" | sort | tr '\n' ' '; }
t "the object is as clang writes it: image and pointer in one segment" [ "$(sections "$T/k.o")" = "__NV_CUDA,__fatbin __NV_CUDA,__nv_fatbin " ]
"$T/seg" "$T/k.o"; t "it says nothing and succeeds" [ $? = 0 ]
t "the image is in a segment of its own, and the pointer where it was" [ "$(sections "$T/k.o")" = "__NV_CUDA,__fatbin __NV_FATBIN,__nv_fatbin " ]
t "only the name of that segment changed" [ "$(cmp -l "$T/before.o" "$T/k.o" | wc -l | tr -d ' ')" -le 8 ]
cp "$T/k.o" "$T/once.o"; "$T/seg" "$T/k.o"; t "a second time changes nothing" cmp -s "$T/once.o" "$T/k.o"
# what is not such an object is left alone: link-time optimization writes LLVM bitcode, and other systems other formats
printf 'BC\xc0\xde and more' > "$T/bitcode.o"; cp "$T/bitcode.o" "$T/b2.o"; "$T/seg" "$T/bitcode.o"; rc=$?; t "a file that is no Mach-O object stays as it is" eval '[ $rc = 0 ] && cmp -s "$T/bitcode.o" "$T/b2.o"'
head -c 200 "$T/before.o" > "$T/cut.o"; cp "$T/cut.o" "$T/c2.o"; "$T/seg" "$T/cut.o" 2> "$T/err"; rc=$?; t "one cut short is said to be so, and not written to" eval '[ $rc != 0 ] && [ -s "$T/err" ] && cmp -s "$T/cut.o" "$T/c2.o"'
"$T/seg" "$T/absent.o" 2> "$T/err"; rc=$?; t "one that is not there is an error" eval '[ $rc != 0 ] && grep -q absent "$T/err"'
if [ "$(uname -s)" = Darwin ] && [ -n "${CI:-}" ]; then   # 260 MB: past the 65,535 pages a chain of pointers starts within
  printf '%s\n' '#include <stdio.h>' 'extern const void *get(void);' 'int main(void) { return *(const char *)get() == 1 ? 0 : 1; }' > "$T/main.c"
  "${K[@]}" -DSIZE=272629760 -c "$T/k.c" -o "$T/big.o" && "$T/seg" "$T/big.o" && "${K[@]}" "$T/main.c" "$T/big.o" -o "$T/big" 2> "$T/err"
  t "Apple's ld links an image larger than 256 MB, and the program finds it" eval '[ -x "$T/big" ] && "$T/big"'
fi
[ $fails = 0 ] && { echo "FATBIN_SEGMENT PASS $n checks"; exit 0; }
echo "FATBIN_SEGMENT FAIL $fails of $n"; exit 1
