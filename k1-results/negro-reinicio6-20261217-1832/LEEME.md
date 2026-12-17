# Pantalla negra en reinicio6 (NVGA 0.6.46), 2026-12-17 ~18:30 local

Conclusión: la causa es casi seguro la única tabla de gamma que se aplicó, cuyo rango salió de basura.
- 18:29:04.151 NVGFB DPMS off, 18:29:06.706 DPMS on (lo provoca `tools/tanda/20-fbr.sh` de la validación de gamma).
- 18:29:06.799 `NVGFB: gamma: 3-channel 1024 x 16-bit table applied`. Es la **única** aplicación desde el arranque
  (gamma-commits 1, gamma-pipe-applied 1 de 15 vistas, 14 bad).
- Isaac ve negro hacia las 18:30. El pipe sigue presentando (flip_ext ok a las 18:32) y WindowServer sigue vivo
  (pid 159), sin informes nuevos en DiagnosticReports (el último de WindowServer es de las 17:39). No aparece ningún Xid.
- La tabla salió de `SetPipeGammaData` (IOPresentment), con min y max sin inicializar. En 0.6.46 NVGA
  la reescaló con ese rango: con un min grande, todas las entradas quedan en 0 → LUT negra. Las 14 tablas bad
  no cambian nada, así que el LUT negro se queda.
- Arreglo: NVGA 0.6.48 (af1bd635, rango [0, 1] fijo), compilado (BUILD PASS). Sin reinstalar no se puede recuperar
  de forma segura: cualquier tabla nueva pasa por el mismo camino.
