# final4 (15-dic, 17:21) — modo normal, bundle sin instalar

Bundle: build/final4 (frontal 171f1625…, NVGMETAL_CHECK PASS), probado con NVGMETAL_BUNDLE y NVG_TANDA_PROBES apuntando a él, bajo .gpu-lock.
Corrieron solo 40-air, 46-mtl-rechazos y 60-gl. Resultado: PASS 32, FAIL 4, SKIP 3 (checks.txt).

Nota: el FAIL "Ajedrez sin caídas este arranque" es falso. El sed de 60-gl.sh:38 capturaba el `usec = 0`, así que boot valía 0 y contaba los 18 .ips antiguos.
Está corregido en este mismo commit. Al recontar con el arranque real (16:35:59) salen 0 informes este arranque, así que el check real es PASS.
