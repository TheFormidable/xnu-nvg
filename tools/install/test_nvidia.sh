#!/bin/bash
# Host test of tools/nvidia.sh: a fake tanda loses NVIDIA's files (quitar) and gets them back from a fake .run (poner).
set -eu
X=$(cd "$(dirname "$0")/../.." && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
# the fake bundle has no Mach-O: on a Mac the real codesign refuses it (signing is tested by the package's rehearsal)
mkdir -p "$T/bin"; printf '#!/bin/sh\nexit 0\n' > "$T/bin/codesign"; chmod +x "$T/bin/codesign"; PATH=$T/bin:$PATH
V=$(python3 -I -c 'import sys; sys.path.insert(0, sys.argv[1]); import driver_versions as d; print(d.DEFAULT_VERSION)' "$X")
d=$T/tanda; L=$d/nvgmetal/NVGMetal.bundle/Contents/vendor-local/$V
mkdir -p "$L/firmware" "$d/firmware/$V" "$T/run/sub/firmware"
echo lib-one > "$T/run/sub/libA.so.$V"; echo lib-two > "$T/run/libB.so.$V"; echo fw > "$T/run/sub/firmware/gsp_ga10x.bin"
cp "$T/run/sub/libA.so.$V" "$L/"; cp "$T/run/libB.so.$V" "$L/"; cp "$T/run/libB.so.$V" "$L/libB.so.1"
cp "$T/run/sub/firmware/gsp_ga10x.bin" "$L/firmware/"; cp "$T/run/sub/firmware/gsp_ga10x.bin" "$d/firmware/$V/"
echo '{}' > "$d/firmware/$V/manifest.json"; echo twin > "$L/libA.so.$V.nvgx"; echo "$V" > "$d/DRIVER"; echo ours > "$d/nuestro"
(cd "$d" && find . -type f | sed 's#^\./##' | xargs sha256sum > SHA256SUMS)
mkdir -p "$d/nvgmetal/NVGMetal.bundle/Contents/MacOS"
echo ours-probe > "$L/libnvg_ngx_probe.so"; echo toolkit > "$L/libcublas.so.12"; echo toolkit > "$L/libcupti.so.13"; echo toolkit > "$L/libz.so.1"; echo gnu > "$L/libstdc++.so.6"
printf 'M x libcublas.so.12 1 aa\n' > "$d/nvgmetal/NVGMetal.bundle/Contents/MacOS/nvg-optional-cublas.manifest"
(cd "$d" && find . -type f ! -name SHA256SUMS | sed 's#^\./##' | xargs sha256sum > SHA256SUMS)
cp -R "$d" "$T/antes"
bash "$X/tools/nvidia.sh" quitar "$d"
if grep -qE 'libcupti|libz\.so|libcublas' "$d/NVIDIA.sha256" || [ -e "$L/libcupti.so.13" ] || [ -e "$L/libz.so.1" ]; then echo "FAIL el toolkit de CUDA quedó en la lista del .run"; exit 1; fi
grep -q 'libstdc++.so.6' "$d/NVIDIA.sha256" || { echo "FAIL libstdc++ fuera de la lista"; exit 1; }   # fetched apart (gccrt)
left=$(grep -rlE '^(lib-one|lib-two|fw|twin)$' "$d" || true)
[ -z "$left" ] || { echo "FAIL queda NVIDIA: $left"; exit 1; }
[ ! -e "$L/libcublas.so.12" ] && [ ! -e "$d/nvgmetal/NVGMetal.bundle/Contents/MacOS/nvg-optional-cublas.manifest" ] && [ ! -e "$L/libnvg_ngx_probe.so" ] || { echo "FAIL toolkit"; exit 1; }
[ "$(cat "$d/FIRMA")" = local ] && [ -f "$d/nuestro" ] && (cd "$d" && sha256sum -c --quiet SHA256SUMS) || { echo "FAIL paquete"; exit 1; }
sed -i.x '/libstdc++/d' "$d/NVIDIA.sha256"
tar -cf - -C "$T/run" . | zstd -q > "$T/payload.zst"
{ printf '#!/bin/sh\nskip=4\n# cabecera\n'; cat "$T/payload.zst"; } > "$T/fake.run"
sed -i.x "s/^NV_SHA=.*/NV_SHA=$(sha256sum "$T/fake.run" | awk '{print $1}')/" "$d/NVIDIA.env"; rm -f "$d"/NVIDIA.*.x
# as on the Mac: the decompressor, the cache and the temp folder live under "Application Support", with a space
S="$T/Application Support"; mkdir -p "$S/tools" "$S/tmp"; printf '#!/bin/sh\nexec zstd -dc\n' > "$S/tools/nvg_unzstd"; chmod +x "$S/tools/nvg_unzstd"
export NVG_UNZSTD="$S/tools/nvg_unzstd" TMPDIR="$S/tmp"
XNVG_CACHE="$S/cache" bash "$X/tools/nvidia.sh" poner "$d" "$T/fake.run"
for f in "nvgmetal/NVGMetal.bundle/Contents/vendor-local/$V/libA.so.$V" "nvgmetal/NVGMetal.bundle/Contents/vendor-local/$V/libB.so.1"  \
         "firmware/$V/gsp_ga10x.bin"; do
  cmp "$d/$f" "$T/antes/$f" || { echo "FAIL $f"; exit 1; }
done
[ ! -e "$L/firmware" ] || { echo "FAIL firmware duplicado en el bundle"; exit 1; }
# DLSS is not in the .run: taken from a copy (tools/dlss.sh); without it, it is left out and the rest installs
D=libnvidia-ngx-dlss.so.310.9.16; R=${L#"$d"/}
dlss() { mkdir -p "$T/dl"; echo dlss-bytes > "$T/dl/$D"; h=$(sha256sum "$T/dl/$D" | awk '{print $1}')
  cp "$T/sums" "$d/NVIDIA.sha256"; printf '%s  %s\n' "$h" "$R/$D" >> "$d/NVIDIA.sha256"
  rm -f "$L/$D"; : > "$d/nvgmetal/NVGMetal.bundle/Contents/MacOS/nvg-optional-dlss.manifest"; rm -rf "$T/cache"; }
cp "$d/NVIDIA.sha256" "$T/sums"
dlss; XNVG_CACHE=$T/cache XNVG_DLSS_DIR=$T/dl XNVG_DLSS_SHA_dlss=$h XNVG_SIN_DESCARGA=1 bash "$X/tools/nvidia.sh" poner "$d" "$T/fake.run" >/dev/null
cmp -s "$L/$D" "$T/dl/$D" || { echo "FAIL DLSS desde copia"; exit 1; }
dlss; : > "$T/nodir"; XNVG_CACHE=$T/nodir/x XNVG_DLSS_DIR=$T/dl XNVG_DLSS_SHA_dlss=$h XNVG_SIN_DESCARGA=1 bash "$X/tools/nvidia.sh" poner "$d" "$T/fake.run" >/dev/null 2>&1
cmp -s "$L/$D" "$T/dl/$D" || { echo "FAIL DLSS sin caché del sistema"; exit 1; }
dlss; XNVG_CACHE=$T/cache XNVG_DLSS_SHA_dlss=$h XNVG_SIN_DESCARGA=1 bash "$X/tools/nvidia.sh" poner "$d" "$T/fake.run" > "$T/o" 2>&1 || { cat "$T/o"; echo "FAIL sin DLSS no instala"; exit 1; }
[ ! -e "$L/$D" ] && [ ! -e "$d/nvgmetal/NVGMetal.bundle/Contents/MacOS/nvg-optional-dlss.manifest" ] && ! grep -q "$D" "$d/NVIDIA.sha256" && grep -q AVISO "$T/o" || { echo "FAIL DLSS omitido a medias"; exit 1; }
echo bad >> "$T/fake.run"
if XNVG_CACHE=$T/cache bash "$X/tools/nvidia.sh" poner "$d" "$T/fake.run" 2>/dev/null; then echo "FAIL aceptó un .run alterado"; exit 1; fi
echo TEST_NVIDIA PASS
