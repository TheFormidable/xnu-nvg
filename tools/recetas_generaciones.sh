#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Los shaders EXACTOS que compiló una app en este Mac (su diario de NVGMetal, recipes.nvgrc: funciones, constantes y
# estados reales), compilados otra vez para cada serie que lleva el driver de NVIDIA, sin la tarjeta y sin GPU.
# Complementa metal/shader/test_generaciones.sh (que prueba cada función de cada metallib con constantes de prueba):
# aquí van las variantes que de verdad pidió una ventana. Ejemplo: «Acerca de este Mac» (System Information) la pinta
# Core Animation con fixed_vert_lpf_* y fixed_frag_lpf_cpf; si una serie no los compila, la ventana sale sin texto.
#
# uso: recetas_generaciones.sh <ws_pipelines> <libnvg_vulkan.dylib | carpeta de libs de NVIDIA> [recipes.nvgrc...]
#   sin diarios: todos los de este usuario ($(getconf DARWIN_USER_CACHE_DIR)com.theformidable.nvgmetal/pipelines/*/)
#   GEN_CC="7.5 8.6 8.9" (RTX 20/GTX 16, 30, 40); la base es la RTX 50 (las plantillas). GEN_OUT: carpeta de salida.
# Escribe «RECETAS PASS ...» y sale con 0 si ninguna serie rechaza una receta que la RTX 50 compila; si no,
# «RECETAS FAIL ...» con cada receta rechazada (función, etapa y motivo) y sale con 1.
set -uo pipefail
[ $# -ge 2 ] || { echo "uso: $0 <ws_pipelines> <libnvg_vulkan.dylib|libs de NVIDIA> [recipes.nvgrc...]" >&2; exit 2; }
B=$1; L=$2; shift 2
X=$(cd "$(dirname "$0")/.." && pwd); R=$X/shader/nvvm_graphics
CCS=${GEN_CC:-7.5 8.6 8.9}
O=${GEN_OUT:-$(mktemp -d "${TMPDIR:-/tmp}/recetas.XXXXXX")}; mkdir -p "$O"
J=("$@")
if [ ${#J[@]} -eq 0 ]; then
  C=$(getconf DARWIN_USER_CACHE_DIR 2>/dev/null)com.theformidable.nvgmetal/pipelines
  while IFS= read -r f; do J+=("$f"); done < <(find "$C" -maxdepth 2 -name recipes.nvgrc -size +16c 2>/dev/null | sort)
fi
[ ${#J[@]} -gt 0 ] || { echo "RECETAS FAIL no hay diarios (recipes.nvgrc)"; exit 1; }
RUN=("$B" recipes "$L" "$R/air2nvvm/templates" "$R/interpose/dp-templates" "$X/metal/frontal/compute-layout" "$X/metal/frontal/graphics-layout")
export NVG_COMPILE_TIMEOUT=${NVG_COMPILE_TIMEOUT:-300}   # una máquina cargada va lenta: nunca es un rechazo

una() {   # <cc|base>: todas las recetas de todos los diarios, con los rechazos en su carpeta
  local c=$1 d=$O/rechazos.$1
  rm -rf "$d"; mkdir -p "$d"
  if [ "$c" = base ]; then NVG_REFUSED_DIR=$d "${RUN[@]}" "${J[@]}" > "$O/$c.txt" 2> "$O/$c.err"
  else NVG_REFUSED_DIR=$d WSP_CC=$c "${RUN[@]}" "${J[@]}" > "$O/$c.txt" 2> "$O/$c.err"; fi
  local r=$?; [ $r -le 1 ] || { echo "RECETAS FAIL ws_pipelines ($c, salida $r): $(tail -2 "$O/$c.err" | tr '\n' ' ')"; exit 1; }
}
motivos() {   # <cc>: cada rechazo como «función  etapa  motivo»
  for j in "$O/rechazos.$1"/*.job; do
    [ -f "$j" ] || continue
    awk '/^stage /{s=$2} /^arg /{if(p=="--entry"||p=="-e"){e=$2}; p=$2} /^error /{sub(/^error /,""); m=$0} END{printf "    %s\t%s\t%s\n", (e?e:"?"), s, substr(m,1,160)}' "$j"
  done | sort -u
}
una base
fail=0; res=
for c in $CCS; do
  una "$c"
  nb=$(grep -c $'\tOK$' "$O/base.txt"); nc=$(grep -c $'\tOK$' "$O/$c.txt")
  fb=$(awk '/^RECIPES /{s+=$(NF-2)} END{print s+0}' "$O/base.txt"); fc=$(awk '/^RECIPES /{s+=$(NF-2)} END{print s+0}' "$O/$c.txt")
  res="$res cc $c: $nc ok, $fc rechazadas (RTX 50: $nb ok, $fb rechazadas);"
  if [ "$fc" -gt "$fb" ]; then fail=1; echo "  cc $c rechaza:"; motivos "$c"; fi
done
sk=$(awk '/^RECIPES /{s+=$NF} END{print s+0}' "$O/base.txt")
[ "$sk" = 0 ] || echo "  nota: $sk recetas saltadas (diario de otra versión de NVGMetal o sin su AIR)"
[ $fail = 0 ] && { echo "RECETAS PASS ${#J[@]} diarios;$res $O"; exit 0; }
echo "RECETAS FAIL ${#J[@]} diarios;$res $O"; exit 1
