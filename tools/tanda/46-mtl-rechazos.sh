#!/bin/bash
# tools/tanda/46-mtl-rechazos.sh RESULTADOS: the NVG-MTL rejection rows closed on the CPU (docs/AUDITORIA-REFERENCIA.md, thread
# "Quitar rechazos que la referencia acepta"), on the GPU through the probes: mesh with resources, indirect and object functions
# (M11, M40: NVG_MESH=1), memoryless (M15), restart (M22), dynamic strides (M7), visibility accumulation, vertex writes,
# storage levels from vertex (2508c38b:docs/historico/RECHAZOS.md); ICB raster state and mesh in ICB
# (M12); argument buffers, textures and the capability answers (M37). Offscreen only, no sudo, timeouts (< 5 min in all).
R=${1:?carpeta de resultados}; mkdir -p "$R" || exit 2
. "$(dirname "$0")/lib-probes.sh"
probes_ok MTL || exit 0
echo "probes: $P  bundle: $B" > "$R/where.txt"
run_probe render 90 mesh NVG_MESH=1
L=$R/render.mesh.log
section "$L" MTL M11 mesh-resources
section "$L" MTL M11 'mesh-object[: ]'
section "$L" MTL M11 mesh-object-tg
section "$L" MTL M11 mesh-object-tex
section "$L" MTL M11 mesh-object-icb
grep -aq '^pipeline mesh  *ok' "$L" && chk PASS MTL M40 "mesh pipelines with NVG_MESH=1 (default-on pending)" || chk FAIL MTL M40 "$(grep -a '^pipeline mesh ' "$L" | head -1 | cut -c1-200)"
section "$L" MTL M15 memoryless
section "$L" MTL M22 restart
section "$L" MTL M7  dynamic-stride
section "$L" MTL 'RECHAZOS(oclusion)' visibility-private
section "$L" MTL 'RECHAZOS(oclusion)' visibility-shared
section "$L" MTL 'RECHAZOS(vertex)' vertex-writes
section "$L" MTL 'RECHAZOS(storage-lod)' vertex-levels
run_probe icb 60 "" NVG_MESH=1
L=$R/icb.log
for s in raster cpu-render cpu-compute cpu-range blit-reset-copy-optimize refusals gpu-range; do
  l=$(grep -a "^section $s " "$L" | tail -1)
  case "$l" in *PASS*) chk PASS MTL M12 "icb $s: ${l#section }";; *FAIL*) chk FAIL MTL M12 "icb $s: ${l#section }";; *) chk SKIP MTL M12 "icb $s: not reached (rc $(cat "$L.rc"))";; esac
done
for n in args textures caps; do
  [ -x "$P/nvgmetal_$n" ] || continue
  run_probe $n 60 ""
  N=$(echo $n | tr a-z A-Z); l=$(grep -a "^NVGMETAL_$N" "$R/$n.log" | tail -1 | cut -c1-200)
  if [[ $l == *PASS* ]]; then chk PASS MTL M37 "$n: $l"; else chk FAIL MTL M37 "$n rc=$(cat "$R/$n.log.rc"): ${l:-?}; $(grep -a '^FAIL' "$R/$n.log" | head -2 | tr '\n' ';' | cut -c1-160)"; fi
done
exit 0
