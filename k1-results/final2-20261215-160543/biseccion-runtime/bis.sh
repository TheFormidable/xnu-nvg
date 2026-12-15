S=/private/tmp/claude-501/s/043404651837/scratchpad; W=~/xnu-nvg-work/wt-diario; T=$S/wt-bis; P=$W/build/final2/nvgmetal-build
OUT=$S/bis-out; mkdir -p $OUT
cd $W; git worktree remove --force $T 2>/dev/null; git worktree add -f --detach $T 8f0de6fa >/dev/null 2>&1 || exit 1
cd $T; ln -sfn $W/vendor-local vendor-local
step(){ n=$1; rev=$2; patch=$3
  cd $T; git checkout -q -f $rev; git clean -fdq native build 2>/dev/null; eval "$patch"; git diff --stat | tail -1
  perl -e 'alarm shift; exec @ARGV' 500 bash native/build_inproc.sh > $OUT/$n-build.log 2>&1 || { echo "$n BUILD FAIL $(tail -1 $OUT/$n-build.log)"; return; }
  rm -rf $OUT/$n; mkdir -p $OUT/$n; cp -R $W/build/final2/nvgmetal/NVGMetal.bundle $OUT/$n/; B=$OUT/$n/NVGMetal.bundle
  cp build/libnvg_abi.dylib build/libnvg_vulkan.dylib $B/Contents/MacOS/; codesign -f -s - $B/Contents/MacOS/libnvg_abi.dylib $B/Contents/MacOS/libnvg_vulkan.dylib 2>/dev/null; codesign -f -s - $B 2>/dev/null
  perl -e 'alarm shift; exec @ARGV' 120 $P/nvgmetal_compute $B $P/nvgmetal_compute.metallib > $OUT/$n-compute.log 2>&1; rc=$?
  echo "### $n ($rev) rc=$rc $(grep -a '^NVGMETAL_COMPUTE' $OUT/$n-compute.log | tail -1)"
  grep -a -E 'NVG_[A-Z0-9_]*(REFUSED|SYSMEM)[A-Z_]*' $OUT/$n-compute.log | sed -E 's/ (size|va|attr2|offset|limit|begin|end|alignment)=[^ ]*//g' | cut -c1-200 | sort | uniq -c | sort -rn | head -5
  rm -rf $OUT/$n
}
step R3 66b195c1 "perl -pi -e 's/if\(!rc&&registration\)rc=nvg_vfd_enable_system_memory\(native_system_memory\);/\(void)native_system_memory;/' native/nvrm_backend.c"
cd $W; git worktree remove --force $T && echo WT_BORRADO
