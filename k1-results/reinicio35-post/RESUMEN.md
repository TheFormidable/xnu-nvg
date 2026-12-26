# reinicio35 (post): candidato

Arranque 2026-12-26 00:45. Pruebas sin abrir apps de Isaac, con cerrojo de GPU.

- Instalado = compilado (5 kexts por UUID, NVGMetal 244/244, NVGGL 3/3, vkpresent). Boot-args sin cambios.
- 0 Xid, 0 hash_mismatch, 0 pánicos, 0 REFUSED en todo el arranque; WindowServer el mismo pid.
- Tanda sin 70-cuda: 82 PASS, 0 FAIL, 11 SKIP (en r34 el FAIL era 0x3d06 IMPORT_OBJECT_FROM_FD; ya no sale).
- Smooth Motion por defecto, sin variables (sonda lanzada por launchd con el entorno de la sesión): 240 presentadas → 480 mostradas.
- Superficies: host-refused 0 en todo el arranque (r34 llevaba 940923); sin fallos de page-on/page-off.
- La lentitud de las 00:48 coincidió con mediaanalysisd al 102 % de CPU justo tras arrancar.
- llama.cpp y Basalt: no usados en r35; ver checks.txt.
