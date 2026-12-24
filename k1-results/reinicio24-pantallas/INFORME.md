# Ajustes > Pantallas en reinicio24 (nvgfbhdr=1): diagnóstico de solo lectura

Síntoma: «Recopilando datos de pantallas». DisplaysExt registra `_defaultMode is nil` (25 modos, 25 de usuario).

- CG: 25 modos (ids 0x1-0x19) con y sin duplicados HiDPI; NINGUNO con Default (0x4). Modo actual 0x2
  (1920x1080@99,6), presente en la lista. CGS: 25.
- NVGFB: ofreció 25 modos propios y guardó 9 temporizaciones de macOS (0x80001000-0x80001008, sin escalado).
- IOFBConfig/IOFBModes (34 = 25 + 9): el ÚNICO con Default es 0x80001000 (1920x1080@60, gemelo del modo 0x1,
  que el driver sí marca Default|Native). CG junta los gemelos, deja 0x1 sin Default y se pierde.
- Por eso 8c4789916 (Default en todas las detalladas; está instalado) no lo arregla: macOS deja uno solo.
  Su comentario además no es exacto: la referencia solo marca las no escaladas en el raster nativo.
- Referencia (nvrm-fb.cpp, getDisplayModes/listBootMode): lista las temporizaciones detalladas EN LUGAR de los
  modos propios, así que no hay gemelos.

Arreglo propuesto (hipótesis, sin probar; requiere kext y reinicio): no ofrecer en getDisplayModes/Count las
detalladas sin escalado ni rotación que repiten un modo propio (o, como la referencia, listar solo un juego).
Comprobar que HDR sigue igual.
