#!/bin/sh
# Mac, CPU only: Apple's AIR of audit-src/audit.metal (docs/AUDITORIA-REFERENCIA.md S1-S11), disassembled.
# usage: build_audit.sh OUT [llvm-dis]
set -eu
cd "$(dirname "$0")"
out=${1:?out dir}; dis=${2:-/opt/local/libexec/llvm-20/bin/llvm-dis}
mkdir -p "$out"
xcrun --sdk macosx metal -std=metal3.1 -c audit-src/audit.metal -o "$out/audit.air" 2> "$out/audit.err" || { cat "$out/audit.err"; exit 1; }
"$dis" "$out/audit.air" -o "$out/audit.ll"
grep -o 'declare [^(]*@air\.[a-z0-9_.]*' "$out/audit.ll" | sort -u > "$out/air-decls.txt"
echo "audit: $(wc -l < "$out/air-decls.txt") AIR declarations"
# second part (M5 visible functions, M8 stage-in, M10 amplification) and M6 (a dynamic library and its user)
xcrun --sdk macosx metal -std=metal3.1 -c audit-src/audit2.metal -o "$out/audit2.air" 2> "$out/audit2.err" || { cat "$out/audit2.err"; exit 1; }
"$dis" "$out/audit2.air" -o "$out/audit2.ll"
for f in audit2-dylib audit2-user; do
  xcrun --sdk macosx metal -std=metal3.1 -c audit-src/$f.metal -o "$out/$f.air" 2> "$out/$f.err" || { cat "$out/$f.err"; exit 1; }
  "$dis" "$out/$f.air" -o "$out/$f.ll"
done
# metallib (the archiver) has no -dynamiclib: the metal driver links the dynamic library, and the user against it (its undefined _Z11m_dyn_scalef)
xcrun --sdk macosx metal -dynamiclib -install_name @executable_path/audit2-dylib.metallib "$out/audit2-dylib.air" -o "$out/audit2-dylib.metallib" 2> "$out/dylib.err" || cat "$out/dylib.err"
xcrun --sdk macosx metal "$out/audit2-user.air" "$out/audit2-dylib.metallib" -o "$out/audit2-user.metallib" 2> "$out/user.err" || cat "$out/user.err"
grep -o 'declare [^(]*@air\.[a-z0-9_.]*' "$out/audit2.ll" | sort -u > "$out/air-decls2.txt"
echo "audit2: $(wc -l < "$out/air-decls2.txt") AIR declarations"
# third part: S10, the reference translator's fixes (Metal 3.2 for its atomics)
xcrun --sdk macosx metal -std=metal3.2 -c audit-src/audit3.metal -o "$out/audit3.air" 2> "$out/audit3.err" || { cat "$out/audit3.err"; exit 1; }
"$dis" "$out/audit3.air" -o "$out/audit3.ll"
grep -o 'declare [^(]*@air\.[a-z0-9_.]*' "$out/audit3.ll" | sort -u > "$out/air-decls3.txt"
echo "audit3: $(wc -l < "$out/air-decls3.txt") AIR declarations"
# fourth part: M12 phase 2, indirect command buffers encoded by a kernel
xcrun --sdk macosx metal -std=metal3.1 -c audit-src/audit4.metal -o "$out/audit4.air" 2> "$out/audit4.err" || { cat "$out/audit4.err"; exit 1; }
"$dis" "$out/audit4.air" -o "$out/audit4.ll"
grep -o 'declare [^(]*@air\.[a-z0-9_.]*' "$out/audit4.ll" | sort -u > "$out/air-decls4.txt"
echo "audit4: $(wc -l < "$out/air-decls4.txt") AIR declarations"
