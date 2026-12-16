# final6 (15-dic, 20:09): modo normal, bundle sin instalar

Bundle: build/final6, compilado sobre HEAD 1876b76b (búfer de ceros para entradas sin enlazar).
Recompilé air2nvvm porque estaba STALE. Después: build_inproc, frontal build_macos y make_bundle. Sin firmar .nvgx.
NVGGL y VT vienen de final5, porque sus fuentes no han cambiado. NVGMETAL_CHECK PASS, frontal f42af748….
Corrió bajo .gpu-lock, contra build/final6 y sin NVG_SYSMEM.
Orden: 40-air, 46-mtl-rechazos, 60-gl y 50-mtl-sondas. No se ejecutó 70-cuda.
Resultado: PASS 50, FAIL 0, SKIP 3 (checks.txt), igual que en final5.
