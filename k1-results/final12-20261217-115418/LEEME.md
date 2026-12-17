# final12 (17-dic, 11:54): modo normal, bundle sin instalar. Esta es la tanda válida.

Compilado sobre HEAD 72deb3cf, que incluye 3291272, 971a57b y b1f3eea (Vista Previa en negro).
La tanda anterior, final12-20261217-114244-sin-b1f3eea, se hizo sin b1f3eea.
Receta de reinicio2: NVGMetal, NVGGL recompilado con nvggl_publish, y VT de reinicio2. Sin kexts.
Ojo: entre medias cambió kernel/accel (nvga_surf.cpp, nvga_cache.cpp), y este build NO lo incluye.
La tanda corrió bajo .gpu-lock sobre el bundle SIN firmar (frontal ce1610bc…), con 40-air, 46, 60-gl y 50-mtl-sondas.
Resultado: PASS 52, FAIL 0, SKIP 3.
Después lo firmé con B2 (55 twins) y NVGMETAL_CHECK volvió a dar PASS. Frontal firmado: c4fe6adb4cb33a1d121fc5be817c2d64589f7805e8aebcd3a334ea263abe8de6
