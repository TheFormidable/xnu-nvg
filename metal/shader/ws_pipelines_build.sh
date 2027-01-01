#!/bin/bash
# Builds ws_pipelines (the CPU check of WindowServer's pipelines, ws_pipelines.c) into OUT, as check_shader.sh builds
# test_shader: libair2nvvm, nvg_shader, nvg_s3, nvg_metallib. Linux or macOS (libnvg_vulkan.dylib as <lib dir>).  usage: ws_pipelines_build.sh OUT [llvm-config]
set -euo pipefail
O=$1; LC=${2:-${LLVM_CONFIG:-llvm-config-18}}
here=$(cd "$(dirname "$0")" && pwd); X=$(cd "$here/../.." && pwd); A2=$X/shader/nvvm_graphics/air2nvvm
VK=${VULKAN_INCLUDE:-}; [ -n "$VK" ] || { [ "$(uname -s)" = Darwin ] && VK=$X/vendor-local/Vulkan-Headers/include || VK=/usr/include; }
mkdir -p "$O"
[ "$(uname -s)" = Darwin ] || LLVM_CONFIG=$LC sh "$A2/build.sh" --lib "$O" 2> "$O/air2nvvm-build.log"
cf="-std=c11 -O1 -g -Wall -Wextra -Werror -Wno-missing-field-initializers -D_GNU_SOURCE"; [ "$(uname -s)" != Darwin ] || cf="$cf -Wno-macro-redefined"; cf="$cf -I$VK -I$X/native/inproc -I$X/metal/core -I$X/metal/shader -I$A2"
objs=
for f in metal/shader/ws_pipelines.c metal/shader/nvg_shader.c metal/shader/nvg_shader_cache.c native/inproc/nvg_s3_pipeline.c \
         native/inproc/nvg_s3_keys.c native/inproc/nvg_s3_keycache.c native/inproc/nvg_s3_twin.c native/inproc/nvg_s3_tess.c native/inproc/nvg_s3_blob.c \
         native/inproc/nvg_s3_compile.c metal/core/nvg_glvc_state.c metal/core/nvg_rules.c metal/core/nvg_sparse.c metal/core/nvg_metallib.c; do
  o=$O/$(basename "$f" .c).o; cc $cf -c "$X/$f" -o "$o"; objs="$objs $o"
done
if [ "$(uname -s)" = Darwin ]; then   # the Mac's libair2nvvm and its link line (air2nvvm/build_macos.sh)
  c++ $objs "$X/build/libair2nvvm.a" $(cat "$X/build/libair2nvvm.link") -o "$O/ws_pipelines"
else
  c++ $objs "$O/libair2nvvm.a" -o "$O/ws_pipelines" $($LC --ldflags) -lLLVM-$($LC --version | cut -d. -f1) -ldl -lpthread
fi
echo "WS_PIPELINES_BUILD PASS $O/ws_pipelines"
