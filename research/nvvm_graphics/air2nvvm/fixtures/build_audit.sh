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
