#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# nvidia.sh: the published package carries nothing of NVIDIA's driver; each user's Mac takes it from NVIDIA's own .run.
#   tools/nvidia.sh quitar DIR [VERSION]   (build, paquete.sh) takes NVIDIA's libraries, firmware and their signed
#       twins (*.nvgx) out of the tanda DIR and writes DIR/NVIDIA.sha256 ("sha256  path" of each) and DIR/NVIDIA.env
#       (version, URL and SHA-256 of the .run, from driver_versions.py). FIRMA=local: tools/firmar.sh signs at install.
#   tools/nvidia.sh poner DIR [FILE.run]   (install, xnvg) finds or downloads that .run, checks its SHA-256, unpacks it
#       (nothing of it is executed), puts every file of NVIDIA.sha256 back by content and re-signs NVGMetal.bundle ad hoc.
# Needs only what macOS ships (curl, shasum, tar, codesign) plus tools/nvg_unzstd (in the package). No Xcode, no Python.
set -euo pipefail
X=$(cd "$(dirname "$0")/.." && pwd -P)
die() { echo "NVIDIA FAIL $*" >&2; exit 1; }
sum() { if command -v shasum >/dev/null 2>&1; then shasum -a 256 "$@"; else sha256sum "$@"; fi; }
B=nvgmetal/NVGMetal.bundle

resumir() {   # rewrite $1/SHA256SUMS over what is in it now
  (cd "$1" && find . -type f ! -name SHA256SUMS ! -name AMFI-OFF ! -path './firmware/*' | sed 's#^\./##' | LC_ALL=C sort \
    | while IFS= read -r f; do sum "$f"; done > SHA256SUMS)
}

sin_toolkit() {   # NVGMetal.bundle without CUDA's toolkit
  local d=$1
  # CUDA toolkit libraries (tools/cuda-toolkit.sh, only on a builder who ran it) are not in the driver's .run: they and
  # their optional manifests stay out of the package; CUDA's cuBLAS/cuDNN are added later with that same script
  # (the names come from that script too, so that a library it adds later does not end up in the list of the .run)
  local t m v extra=()
  while IFS= read -r t; do for v in "$d/$B"/Contents/vendor-local/*/; do extra+=("$v$t"); done
  done < <(LC_ALL=C grep -oE 'lib/lib[A-Za-z0-9_+-]+\.so[.0-9]*' "$X/tools/cuda-toolkit.sh" | sed 's#.*/##' | grep -vE '^lib(stdc\+\+|gcc_s)\.' | sort -u)
  for t in "${extra[@]}" "$d/$B"/Contents/vendor-local/*/lib{cublas,cudart,cudnn,cufft,curand,cusolver,cusparse,npp,nvblas,nvfatbin,nvJitLink,nvjpeg,nvrtc}*; do
    [ -f "$t" ] || continue
    for m in "$d/$B"/Contents/MacOS/nvg-optional-*.manifest; do
      [ -f "$m" ] && awk -v n="$(basename "$t")" '$1 == "M" && $3 == n { f = 1 } END { exit !f }' "$m" && rm -f "$m" "$m.json"
    done
    rm -f "$t" "$t.nvgx"; echo "fuera del paquete (toolkit de CUDA, no viene en el .run): $(basename "$t")"
  done
}

quitar() {
  local d=$1 ver=${2:-} f n=0
  [ -n "$ver" ] || ver=$(cat "$d/DRIVER" 2>/dev/null || true)
  [ -n "$ver" ] || die "no sé la versión de NVIDIA de $d"
  python3 -I - "$X" "$ver" > "$d/NVIDIA.env" <<'PY' || die "driver_versions.py no conoce la versión"
import sys; sys.path.insert(0, sys.argv[1]); import driver_versions as d
i = d.DRIVERS[sys.argv[2]]
print(f"NV_VER={sys.argv[2]}\nNV_RUN={i['runfile']}\nNV_URL={i['url']}\nNV_SHA={i['archive_sha256']}")
PY
  sin_toolkit "$d"
  # libnvg_ngx_probe.so is ours but statically links NVIDIA's proprietary DLSS SDK: not distributed (pending legal answer)
  rm -f "$d/$B"/Contents/vendor-local/*/libnvg_ngx_probe.so "$d/$B"/Contents/MacOS/nvg-optional-ngxprobe.manifest*
  # a tanda built before make_bundle left them out: not listed, so the install does not put them back either
  rm -rf "$d/$B"/Contents/vendor-local/*/32
  [ ! -d "$d/firmware" ] || rm -rf "$d/$B"/Contents/vendor-local/*/firmware
  : > "$d/NVIDIA.sha256"
  local roots=()
  [ -d "$d/$B/Contents/vendor-local" ] && roots+=("$B/Contents/vendor-local")
  [ -d "$d/firmware" ] && roots+=("firmware")
  [ ${#roots[@]} -gt 0 ] || die "$d no tiene nada de NVIDIA que quitar (¿ya es un paquete sin NVIDIA?)"
  find "$d/$B/Contents/vendor-local" -name '*.nvgx' -type f -delete 2>/dev/null || true
  while IFS= read -r f; do
    (cd "$d" && sum "$f") >> "$d/NVIDIA.sha256"; rm -f "$d/$f"; n=$((n + 1))
  done < <(cd "$d" && find "${roots[@]}" -type f ! -name '*.json' ! -name SHA256SUMS ! -name 'libnvg_*' | LC_ALL=C sort)
  [ $n -gt 0 ] || die "no quité ningún archivo"
  # the builder's signature covered NVIDIA's files and his CA: the user's Mac signs again (tools/firmar.sh)
  echo local > "$d/FIRMA"; rm -rf "$d/efi-kexts" "$d/AMFI-OFF"
  [ ! -f "$d/SHA256SUMS" ] || resumir "$d"   # the sums of what the package still holds
  echo "NVIDIA QUITADO $n archivos ($ver)"
}

bajar() {   # CACHE HOME: NVIDIA's .run into CACHE, resumed and checked. XNVG_LIMITE_DESCARGA (epoch): 75 if it is not in by then
  local p=$1/$NV_RUN.part h t=() rc=0
  mkdir -p "$1"
  echo "Descargando el driver de NVIDIA $NV_VER desde NVIDIA (se usa bajo la licencia de NVIDIA): $NV_URL"
  if [ -n "${XNVG_LIMITE_DESCARGA:-}" ]; then
    h=$((XNVG_LIMITE_DESCARGA - $(date +%s))); [ "$h" -gt 0 ] || pendiente
    t=(--max-time "$h" --retry-max-time "$h"); fi
  curl -fL --proto '=https' --tlsv1.2 --retry 3 ${t[@]+"${t[@]}"} -C - -o "$p" "$NV_URL" || rc=$?
  [ $rc != 28 ] || [ ${#t[@]} = 0 ] || pendiente
  [ $rc = 0 ] || die "no pude descargarlo (¿sin red?). Bájalo de $NV_URL, déjalo en $2/Downloads y repite (o repite con red: continúa donde quedó)"
  h=$(sum "$p" | awk '{print $1}')
  [ "$h" = "$NV_SHA" ] || { rm -f "$p"; die "$p: SHA-256 $h, se esperaba $NV_SHA"; }
  mv "$p" "$1/$NV_RUN"
}
pendiente() { echo "NVIDIA PENDIENTE la descarga no ha terminado; lo bajado se guarda" >&2; exit 75; }

descargar() {   # only the download, for an install that is waiting for it (tools/install/segundo_plano.sh)
  . "$1/NVIDIA.env"; local cache=${XNVG_CACHE:-/Library/Application Support/xnu-nvg/descargas}
  [ -f "$cache/$NV_RUN" ] || bajar "$cache" "$(eval echo "~${SUDO_USER:-$(id -un)}")"
}

poner() {
  local d=$1 run=${2:-} h f home tmp z
  [ -f "$d/NVIDIA.env" ] && [ -f "$d/NVIDIA.sha256" ] || die "$d no es un paquete sin NVIDIA"
  . "$d/NVIDIA.env"
  home=$(eval echo "~${SUDO_USER:-$(id -un)}")
  local cache=${XNVG_CACHE:-/Library/Application Support/xnu-nvg/descargas}
  if [ -z "$run" ]; then
    for f in "$cache/$NV_RUN" "$d/$NV_RUN" "$home/Downloads/$NV_RUN"; do [ -f "$f" ] && { run=$f; break; }; done
  fi
  if [ -z "$run" ] && [ "${XNVG_SIN_DESCARGA:-0}" = 1 ]; then die "--no-descarga: falta $NV_RUN en $home/Downloads. Bájalo de $NV_URL y repite"; fi
  if [ -z "$run" ]; then
    bajar "$cache" "$home"; run=$cache/$NV_RUN
  else
    h=$(sum "$run" | awk '{print $1}'); [ "$h" = "$NV_SHA" ] || die "$run: SHA-256 $h, se esperaba $NV_SHA"
  fi
  local skip; skip=$(head -n 40 "$run" | LC_ALL=C sed -n 's/^skip=\([0-9][0-9]*\)$/\1/p' | head -n 1)
  [ -n "$skip" ] && [ "$skip" -gt 1 ] && [ "$skip" -lt 100000 ] || die "cabecera del .run no reconocida"
  z=${NVG_UNZSTD:-$X/tools/nvg_unzstd}; [ -x "$z" ] || z=$(command -v zstd) || die "falta tools/nvg_unzstd"
  local dz=("$z"); case $z in */zstd) dz=("$z" -dc);; esac   # the path has a space: "Application Support"
  tmp=$(mktemp -d "${TMPDIR:-/tmp}/xnvg-nvidia.XXXXXX") || die tmp
  # shellcheck disable=SC2064
  trap "rm -rf '$tmp'" EXIT
  echo "Desempaquetando (1-2 min)..."
  # cat drains what tar leaves after the end of the archive: without it pipefail would see SIGPIPE
  tail -n +"$skip" "$run" | "${dz[@]}" | { tar -xf - -C "$tmp" && cat >/dev/null; } || die "no pude desempaquetar $run"
  (cd "$tmp" && find . -type f -exec sh -c 'if command -v shasum >/dev/null 2>&1; then shasum -a 256 "$@"; else sha256sum "$@"; fi' _ {} +) > "$tmp.idx"
  local n=0 src b fuera=""
  while read -r h f; do
    case $f in /*|*..*) die "ruta no válida en NVIDIA.sha256: $f";; esac
    src=$(awk -v h="$h" '$1 == h { sub(/^[^ ]+ +/, ""); print; exit }' "$tmp.idx")
    b=${f##*/}
    if [ -z "$src" ]; then
      case $b in libnvidia-ngx-dlss*.so.*|libstdc++.so.6|libgcc_s.so.1) ;; *) rm -f "$tmp.idx"; die "el .run no contiene $f ($h)";; esac
      # DLSS is not in the .run (tools/dlss.sh); it is optional: without it everything else installs
      local dc=$cache rc=0   # without root the system cache cannot be made: the work folder serves then
      mkdir -p "$dc" 2>/dev/null && [ -w "$dc" ] || dc=$tmp/dlss
      mkdir -p "$dc"
      case $b in   # GNU's runtime libraries come from conda-forge, checked by SHA-256 there and against NVIDIA.sha256 here
        libstdc++*|libgcc_s*)
          if [ "${XNVG_SIN_DESCARGA:-0}" != 1 ] && [ ! -s "$dc/$b" ]; then bash "$X/tools/cuda-toolkit.sh" "$dc" gccrt || rc=1; fi
          [ -s "$dc/$b" ] || rc=1 ;;
        *) bash "$X/tools/dlss.sh" "$dc" "$b" || rc=$? ;;
      esac
      [ $rc != 2 ] || { rm -f "$tmp.idx"; die "$b descargado no es el esperado"; }
      if [ $rc = 0 ] && [ "$(sum "$dc/$b" | awk '{print $1}')" = "$h" ]; then cp "$dc/$b" "$tmp/$b"; src=$b
      else
        local s=${b#libnvidia-ngx-}; s=${s%%.so.*}
        case $b in libstdc++*) s=stdcxx; rm -f "$d/$B/Contents/MacOS/nvg-optional-nvapi.manifest"*;; libgcc_s*) s=gccs; rm -f "$d/$B/Contents/MacOS/nvg-optional-nvapi.manifest"*;; esac
        rm -f "$d/$B/Contents/MacOS/nvg-optional-$s.manifest" "$d/$B/Contents/MacOS/nvg-optional-$s.manifest.json"
        fuera="$fuera $f"; echo "AVISO: sin $b: se instala sin esa parte (DLSS o voltaje de la GPU)"; continue
      fi
    fi
    mkdir -p "$d/$(dirname "$f")"; cp "$tmp/$src" "$d/$f"; chmod 644 "$d/$f"; n=$((n + 1))
  done < "$d/NVIDIA.sha256"
  if [ -n "$fuera" ]; then   # what was left out is no longer expected
    for f in $fuera; do awk -v f="$f" '$2 != f' "$d/NVIDIA.sha256" > "$d/NVIDIA.sha256.n" && mv "$d/NVIDIA.sha256.n" "$d/NVIDIA.sha256"; done
  fi
  rm -f "$tmp.idx"
  (cd "$d" && sum -c NVIDIA.sha256 >/dev/null) || die "las copias no coinciden"
  # the signature of a file that is not Mach-O (the manifests) lives in an xattr, which the package does not carry: every
  # file beside the frontal is signed again first (as make_bundle.sh does), then the bundle
  if [ -d "$d/$B" ] && command -v codesign >/dev/null 2>&1; then
    for f in "$d/$B"/Contents/MacOS/*; do [ "${f##*/}" = NVGMetal ] || codesign -s - --force "$f" >/dev/null || die "firma de ${f##*/}"; done
    codesign -s - --force "$d/$B" >/dev/null || die "firma de NVGMetal.bundle"
  fi
  [ ! -f "$d/SHA256SUMS" ] || resumir "$d"
  echo "NVIDIA PUESTO $n archivos ($NV_VER) desde $run"
}

case ${1:-} in
  sin-toolkit) sin_toolkit "${2:?sin-toolkit DIR}";;
  quitar) quitar "${2:?quitar DIR}" "${3:-}";;
  poner) poner "${2:?poner DIR}" "${3:-}";;
  descargar) descargar "${2:?descargar DIR}";;
  resumir) resumir "${2:?resumir DIR}";;
  *) sed -n 3,9p "$0"; exit 2;;
esac
