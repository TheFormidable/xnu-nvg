#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# NVGGL E4b-0 host test (Linux x86_64): the forwarders gen_forward.py writes, as ELF, over a fake renderer
# (test/fake_renderer.c) that has stack arguments, vector arguments, a struct by value and pointer outputs; then the log
# nvggl.c writes. Same stubs and same nvggl.c as the Mac bundle, but symbol names without the underscore.
set -eu
H=$(cd "$(dirname "$0")" && pwd)
O=${1:-${TMPDIR:-/tmp}/nvggl-host}; rm -rf "$O"; mkdir -p "$O"
[ "$(uname -m)" = x86_64 ] || { echo "SKIP: x86_64 only"; exit 0; }
CC=${CC:-cc}
python3 -I "$H/gen_forward.py" "$H/../../macos-24H241/AppleMetalOpenGLRenderer.exports.txt" "$O" --elf
# every other export of the real list as a trivial function; gldTestObject stays out (the missing-entry path)
sed -n 's/^_//p' "$H/../../macos-24H241/AppleMetalOpenGLRenderer.exports.txt" |
    grep -vxE 'gldCreateContext|gldPopulateContextDispatch|gldGetVersion|gldFlushContext|gldFlushQueue|gldTestObject' |
    sed 's/.*/int &(void) { return 0; }/' > "$O/fake_rest.c"
W="-std=gnu11 -Wall -Wextra -Werror -O1 -g"
SAN="-fsanitize=address,undefined -fno-sanitize-recover=all"
$CC $W -fPIC -shared "$H/test/fake_renderer.c" "$O/fake_rest.c" -o "$O/libfake_renderer.so"
$CC $W $SAN -fPIC -shared -fvisibility=hidden -I "$O" "$H/nvggl.c" "$O/nvggl_forward.S" -o "$O/libnvggl.so" -ldl -lpthread
$CC $W $SAN "$H/test/drive.c" -o "$O/drive" -ldl -lpthread
n=$(nm -D --defined-only "$O/libnvggl.so" | awk '$2 == "T"' | wc -l | tr -d ' ')
want=$(grep -c . "$H/../../macos-24H241/AppleMetalOpenGLRenderer.exports.txt")
fails=0
[ "$n" = "$want" ] && echo "ok   $n exports, the renderer's $want" || { echo "FAIL exports $n, want $want"; fails=$((fails + 1)); }
LOG=$O/nvggl.log
NVGGL_RENDERER=$O/libfake_renderer.so NVGGL_LOG=$LOG "$O/drive" "$O/libnvggl.so" || fails=$((fails + 1))
has() { if grep -qE "$1" "$LOG"; then echo "ok   log: $1"; else echo "FAIL log: falta /$1/"; fails=$((fails + 1)); fi; }
has '^NVGGL E4b-0 forwarder: 133/134 entry points resolved in Apple.s renderer, the rest fail'
has '^#1 gldCreateContext a=\[0x[0-9a-f]+ 0x1 0x2 0x3 0x4 0x5\] s=\[0x3c 0x258\]'
has '^   -> gldCreateContext ret=0x21c'
has '^   -> a0: 2 of [0-9]+ words changed \(\+0x0\.\.\+0x8\), 1 now point into code: \+0x0=0x2a3 '
has '^   -> a1: 975 of 1024 words changed \(\+0x0\.\.\+0x1e70\), 975 now point into code: \+0x0=0x[0-9a-f]+ libfake_renderer\.so\+0x'
has '^#16 gldFlushContext '
has '^NVGGL calls:.* gldCreateContext=8001 .*gldFlushContext=20 '
if grep -qE '^#17 gldFlushContext' "$LOG"; then echo "FAIL log: more than 16 calls logged"; fails=$((fails + 1)); else echo "ok   log: 16 calls per entry point"; fi
$CC $W -I "$H" "$H/test/extra_test.c" "$H/nvggl_extra.S" -o "$O/extra_test"
"$O/extra_test" || fails=$((fails + 1))
$CC $W "$H/test/vsync_test.c" -o "$O/vsync_test"
"$O/vsync_test" || fails=$((fails + 1))
echo "test_nvggl: $fails fallos"
[ "$fails" = 0 ]
