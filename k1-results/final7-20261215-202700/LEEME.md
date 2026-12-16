# final7 (15-dic, 20:28): modo normal, bundle sin instalar

Bundle: build/final7, compilado sobre HEAD 5ac41186 (incluye aabc9cd8, 2d814317, 698923b3 y fd25aba0).
Recompilé air2nvvm porque estaba STALE. Después: build_inproc, frontal build_macos y make_bundle. Sin .nvgx.
NVGGL y VT vienen de final6, porque sus fuentes no han cambiado. NVGMETAL_CHECK PASS, frontal 68876434….
Corrió bajo .gpu-lock (entré tras esperar 3×30 s), contra build/final7 y sin NVG_SYSMEM.
Orden: 40-air, 46-mtl-rechazos, 60-gl y 50-mtl-sondas. No se ejecutó 70-cuda.
Resultado: PASS 50, FAIL 0, SKIP 3 (checks.txt), igual que en final6.
