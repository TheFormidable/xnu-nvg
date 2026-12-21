#!/bin/sh
# Construye libnvg_ngx_probe.so (sonda NGX v2).
# Toolchain: conda-forge gxx_linux-64 13.4 + sysroot_linux-64 2.17 (glibc 2.17), para que la .so
# solo pida símbolos glibc <= 2.17 (como las libs NVIDIA, que piden <= 2.9).
#   micromamba create -p $TC -c conda-forge 'gxx_linux-64=13' 'sysroot_linux-64=2.17'
# El specs de conda añade -rpath $TC/lib; norpath.specs es una copia sin esa regla.
# DLSS: NVIDIA/DLSS tag v310.9.16 (commit 9981c6350dc58c0ce21f024fd65e31e851c31689).
set -e
TC=${TC:?ruta del toolchain conda}
DLSS=${DLSS:?ruta del repo NVIDIA/DLSS v310.9.16}
VKINC=${VKINC:?carpeta con vulkan/*.h (Vulkan-Headers)}
CXX=$TC/bin/x86_64-conda-linux-gnu-g++
SPECS=$TC/lib/gcc/x86_64-conda-linux-gnu/13.4.0/specs
sed 's|%{!static:-rpath [^}]*}||' "$SPECS" > norpath.specs
printf '{ global: nvg_ngx_probe_*; local: *; };\n' > exports.map
$CXX -specs=norpath.specs -std=c++17 -shared -fPIC -O2 -fvisibility=hidden -Wall \
  -I"$DLSS/include" -I"$VKINC" -o libnvg_ngx_probe.so nvg_ngx_probe.cpp \
  "$DLSS/lib/Linux_x86_64/libnvsdk_ngx.a" \
  -static-libstdc++ -static-libgcc -ldl -lpthread \
  -Wl,--no-undefined -Wl,--version-script=exports.map -Wl,--as-needed -Wl,--hash-style=both \
  -Wl,-soname,libnvg_ngx_probe.so
"$TC/bin/x86_64-conda-linux-gnu-strip" --strip-debug libnvg_ngx_probe.so
