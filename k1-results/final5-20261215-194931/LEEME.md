# final5 (15-dic, 19:49): modo normal, bundle sin instalar

Bundle: build/final5, compilado sobre HEAD 34ac0c39 (incluye dea0244 y los commits de M11 ddf42e81, aa2766c2, 34ac0c39, 6fb025de y 9b405efe).
Recompilé air2nvvm porque el frontal lo rechazaba por STALE (air2nvvm.cpp es más nuevo). Después: build_inproc, frontal build_macos y make_bundle. Sin firmar .nvgx.
NVGGL y VT vienen de final3, porque sus fuentes no han cambiado desde 485671f. NVGMETAL_CHECK PASS, frontal 767853fc….
Corrió bajo .gpu-lock, con NVGMETAL_BUNDLE y NVG_TANDA_PROBES apuntando a build/final5 y sin NVG_SYSMEM.
Orden: 40-air, 46-mtl-rechazos, 60-gl y 50-mtl-sondas. No se ejecutó 70-cuda.
Resultado: PASS 50, FAIL 0, SKIP 3 (checks.txt).
