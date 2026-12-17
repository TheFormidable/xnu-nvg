# final8 (17-dic, 10:06): modo normal, bundle sin instalar

Bundle: build/final8, compilado sobre HEAD 0d6887aa (incluye c48fb42: NVG_TLV_GUARD apagado por defecto).
Receta de final7: build_inproc, frontal build_macos y make_bundle. Esta vez air2nvvm no estaba STALE. Sin .nvgx.
NVGGL y VT vienen de final7. NVGMETAL_CHECK PASS, frontal 4551cb6f….
Corrió bajo .gpu-lock, contra build/final8 y sin NVG_SYSMEM.
Orden: 40-air, 46-mtl-rechazos, 60-gl y 50-mtl-sondas.
Resultado: PASS 50, FAIL 0, SKIP 3 (checks.txt).
