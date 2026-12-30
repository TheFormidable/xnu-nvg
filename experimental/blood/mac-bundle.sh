#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Blood does not run on Intel Macs. This builds x86_64 macOS objects on Linux (no Apple SDK needed: the compile
# steps are captured, the link step is left to the Mac) and packs them with the C tests into one tarball.
# Usage: BLOOD=/path/to/blood experimental/blood/mac-bundle.sh out.tar.gz
set -eu
here=$(cd "$(dirname "$0")" && pwd)
core=$here/../../metal/core
B=${BLOOD:-blood}
case ${1:?usage: mac-bundle.sh out.tar.gz} in /*) out=$1 ;; *) out=$PWD/$1 ;; esac
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
d=$tmp/blood-mac
mkdir -p "$d/obj" "$d/shim" "$d/core" "$tmp/home"
# clang wrapper: keep a copy of every object it compiles
cat > "$tmp/cc" <<WRAP
#!/bin/sh
clang "\$@" || exit \$?
case " \$* " in *" -c "*) p=; for a in "\$@"; do [ "\$p" = -o ] && cp "\$a" "$d/obj/\$(basename "\${a%%.tmp.*}")"; p=\$a; done ;; esac
WRAP
chmod +x "$tmp/cc"
# the link step fails on purpose (no macOS linker here)
(cd "$here/mtl" && HOME=$tmp/home BLOOD_CC=$tmp/cc "$B" build . --release --target x86_64-apple-darwin --emit cdylib -o "$tmp/x.dylib" >"$tmp/build.log" 2>&1) || true
ls "$d"/obj/*.o >/dev/null 2>&1 || { cat "$tmp/build.log"; exit 1; }
heads="nvg_heap_math.h nvg_fps_limit.h nvg_frame_stats.h nvg_game_priority.h nvg_memmgr.h nvg_vramgate.h"
python3 -I "$here/shim/gen.py" "$core" "$d/shim" $heads
for h in $heads nvg_surface_rules.h; do cp "$core/$h" "$d/core/"; done
for t in heap_math fps_limit frame_stats game_priority memmgr vramgate; do cp "$core/test_$t.c" "$d/shim/"; done
cp "$here/difftest.c" "$here/bench.c" "$d/"
cp "$here/mac-run.sh" "$d/run.sh"
tar -czf "$out" -C "$tmp" blood-mac
