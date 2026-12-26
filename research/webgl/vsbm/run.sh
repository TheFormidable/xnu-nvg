#!/bin/zsh
# MSL pairs p*.{vert,frag}.metal through nvgmetal_msl in the states Brave asks for. p0 is our own volume shader; pairs
# captured with cdp_shaders.py are third-party: keep them local, never commit them.
# usage: run.sh BUNDLE  (cold: empties NVGMetal's s3keys/pipelines for the run, restores them after)
X=${0:A:h:h:h:h}; B=$1; M=${0:A:h}
clang -fobjc-arc -O1 -framework Foundation -framework Metal -framework IOKit "$X/metal/frontal/tools/nvgmetal_msl.m" -o "$X/build/nvgmetal_msl" || exit 2
C="$(getconf DARWIN_USER_CACHE_DIR)com.theformidable.nvgmetal"; K="$C.bak-vsbm-$$"; mkdir -p "$K"; mv "$C"/s3keys.bin "$C"/pipelines "$K/" 2>/dev/null
F0="ANGLEUseSampleCompareGradient=0,ANGLERasterizerDisabled=0,ANGLEWriteHelperSampleMask=0"
T=$(mktemp -d)
for p in $M/p*.vert.metal; do n=${p:t:r:r}
  # ANGLE's own substitutions before newLibraryWithSource (mtl_msl_utils): attribute slots in declaration order, no XFB
  awk '/__unassigned_attribute__/{sub(/__unassigned_attribute__/, "[[attribute(" a++ ")]]")} {gsub(/ANGLE_@@XFB-OUT@@/, ""); gsub(/@@XFB-Bindings@@/, ""); print}' $M/$n.vert.metal > $T/$n.vert.metal
  # ANGLE_ALPHA0: the alpha of color(0), filled in by ANGLE (mtl_msl_utils) after translation
  a0=$(awk '/struct ANGLE_FragmentOut/{f=1} f && /\[\[color\(0\)\]\]/{print $2; exit}' $M/$n.frag.metal)
  sed "s/^#define ANGLE_ALPHA0\$/#define ANGLE_ALPHA0 ANGLE_fragmentOut.$a0.a/" $M/$n.frag.metal > $T/$n.frag.metal
  for v in "80 0 0 1|ANGLEMultisampledRendering=0,ANGLEDepthWriteEnabled=0,ANGLEEmulateAlphaToCoverage=0" \
           "80 260 260 1|ANGLEMultisampledRendering=0,ANGLEDepthWriteEnabled=1,ANGLEEmulateAlphaToCoverage=0" \
           "80 260 260 4|ANGLEMultisampledRendering=1,ANGLEDepthWriteEnabled=1,ANGLEEmulateAlphaToCoverage=0" \
           "80 260 260 4|ANGLEMultisampledRendering=1,ANGLEDepthWriteEnabled=1,ANGLEEmulateAlphaToCoverage=1"; do
    echo "== $n ${v%%|*} ${v#*|}"
    env NVGMSL_FC="$F0,${v#*|}" __GL_SHADER_DISK_CACHE=0 "$X/build/nvgmetal_msl" "$B" "$T/$n.vert.metal" "$T/$n.frag.metal" ${=v%%|*} 2>&1 | grep -E "^(pipeline|NVGMETAL_MSL)" | cut -c1-600
  done
done
rm -rf "$T" "$C"/s3keys.bin "$C"/pipelines; mv "$K"/* "$C/" 2>/dev/null; rmdir "$K"
