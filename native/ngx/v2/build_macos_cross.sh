#!/bin/sh
# Construye libnvg_ngx_probe.so (Linux x86_64, glibc <= 2.17) desde macOS con clang/lld de conda-forge; mismos flags que
# build.sh. Toolchain (noarch + osx-64):
#   micromamba create -p $TC -c conda-forge clang=19 clangxx=19 lld=19 llvm-tools=19 sysroot_linux-64=2.17 \
#     libstdcxx-devel_linux-64=13 libgcc-devel_linux-64=13
# Uso: TC=... DLSS=<NVIDIA/DLSS v310.9.16> VKINC=<Vulkan-Headers/include> build_macos_cross.sh SALIDA
set -e
: "${TC:?ruta del toolchain conda}" "${DLSS:?ruta de NVIDIA/DLSS v310.9.16}" "${VKINC:?carpeta con vulkan/*.h}"
T=x86_64-conda-linux-gnu; SRC=$(cd "$(dirname "$0")" && pwd); mkdir -p "${1:?salida}"; OUT=$(cd "$1" && pwd)
G=$(echo "$TC"/lib/gcc/$T/*)
printf '{ global: nvg_ngx_probe_*; local: *; };\n' > "$OUT/exports.map"
# -nostartfiles sin crti/crtn: su _init llama a __gmon_start__ por la PLT (lld) y el cargador (inproc_manifest.py) no
# admite esa reubicación; .init_array (constructores de C++) sigue, por crtbeginS/crtendS
"$TC/bin/clang++" --target=$T --sysroot="$TC/$T/sysroot" --gcc-toolchain="$TC" -fuse-ld="$TC/bin/ld.lld" \
  -std=c++17 -shared -nostartfiles "$G/crtbeginS.o" -fPIC -O2 -fvisibility=hidden -Wall -Wno-missing-braces \
  -I"$DLSS/include" -I"$VKINC" -o "$OUT/libnvg_ngx_probe.so" "$SRC/nvg_ngx_probe.cpp" \
  "$DLSS/lib/Linux_x86_64/libnvsdk_ngx.a" \
  -static-libstdc++ -static-libgcc -ldl -lpthread "$G/crtendS.o" \
  -Wl,--no-undefined -Wl,--version-script="$OUT/exports.map" -Wl,--as-needed -Wl,--hash-style=both \
  -Wl,-soname,libnvg_ngx_probe.so
"$TC/bin/llvm-strip" --strip-debug "$OUT/libnvg_ngx_probe.so"
