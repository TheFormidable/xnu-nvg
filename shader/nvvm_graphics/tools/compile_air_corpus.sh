#!/bin/bash
# Compile the Metal sources of this folder to AIR with Apple's Metal toolchain.
# CPU only: runs xcrun metal/metallib, never opens a Metal device, never touches the GPU.
# Output: out/<path>.air (bitcode), out/<path>.ll (textual AIR), out/<path>.metallib, out/<path>.log, out/index.tsv
set -u
cd "$(dirname "$0")"
xcrun --find metal >/dev/null 2>&1 || { echo "no Metal toolchain: xcodebuild -downloadComponent MetalToolchain"; exit 2; }
rm -rf out; mkdir -p out
{ sw_vers; xcrun -sdk macosx metal --version 2>&1; xcodebuild -version 2>&1; } > out/toolchain.txt
printf 'source\tstd\tair\tll\tmetallib\n' > out/index.tsv
find src -name '*.metal' | sort | while read -r f; do
  rel=${f#src/}; o=out/${rel%.metal}; mkdir -p "$(dirname "$o")"; ok=; used=
  for std in metal3.2 metal3.1 metal3.0 macos-metal2.4; do
    if xcrun -sdk macosx metal -std=$std -fno-fast-math -c "$f" -o "$o.air" >"$o.log" 2>&1; then ok=1; used=$std; break; fi
  done
  ll=0; lib=0
  if [ -n "$ok" ]; then
    xcrun -sdk macosx metal -std=$used -fno-fast-math -S -emit-llvm -c "$f" -o "$o.ll" >>"$o.log" 2>&1 && ll=1
    xcrun -sdk macosx metallib "$o.air" -o "$o.metallib" >>"$o.log" 2>&1 && lib=1
  fi
  printf '%s\t%s\t%s\t%s\t%s\n' "$rel" "${used:-FAIL}" "${ok:-0}" "$ll" "$lib" >> out/index.tsv
done
( cd out && tar czf ../air-corpus-out.tgz . )
echo "done: $(grep -c . out/index.tsv) lines; $(awk -F'\t' '$3==1' out/index.tsv | wc -l) compiled"
