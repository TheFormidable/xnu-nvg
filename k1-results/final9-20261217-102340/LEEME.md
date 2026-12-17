# final9 (17-dic, 10:23): modo normal, bundle sin instalar

Bundle: build/final9, compilado sobre HEAD 8efa4692 (incluye 12a9082 NVG_ZOMBIES, apagado; 41367f5, el arreglo ARC; y f1398c1).
Receta de final8. NVGGL y VT vienen de final8. NVGMETAL_CHECK PASS, frontal ede87d56….
Corrió bajo .gpu-lock, contra build/final9 y sin NVG_SYSMEM.
Orden: 40-air, 46-mtl-rechazos, 60-gl y 50-mtl-sondas.
Resultado: PASS 51, FAIL 1, SKIP 3 (checks.txt).
FAIL: MTL M11 mesh-object-tex (sonda nueva de ad5d4753). Los dos lados salen a 0x00000000 cuando se espera ff996633 / ff0099cc: 4096 texels mal, status 4.
