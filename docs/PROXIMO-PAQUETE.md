# Próximo paquete (reinicio25): sin cerrar

Base: reinicio24 (`f150e897`), instalado. Nada de esto está instalado.

## Qué entra

| commit | qué | revisado | validado |
|---|---|---|---|
| `78ab027b` | NVGFB: oculta la temporización gemela del modo nativo (Ajustes → Pantallas con HDR) | prueba de host 32/32; compila en el Mac | no |
| `19dd6615`, `7e66b14b` | libnvg_abi: tablas de objetos, binds y genéricos a 262144 (No Man's Sky) | prueba de host; `19dd6615` compila en el Mac | no |
| `d782c668` | NVGA: libera semáforos al parar y retiene el portador de RMT (su caso de 8 plazas llenas no cambia nada, F3) | leído; CI compila el kext | no |
| `4c41f857` | NVGA: `sudo sysctl debug.nvga_dumpsurf=1` escribe el estado de las capas (fondo negro) | leído; CI compila el kext | no |
| `d949cda4` | NVGMetal: expone las cifras del asignador, prueba y análisis de memoria agotada; sin arreglo nuevo | leído; prueba de host | no |
| `9dd5fb05`, `8e14921e` | vfd: liberar un cliente RM con su device libera el árbol; `fopen` admite `rt` (hallazgos de CUPTI y libcuda) | comparado con el RM; prueba de host del desmontaje, con rechazo y reintento | no |
| `c12be4df` | NVGRM y NVGA: no devolver páginas que aún pueden usarse (canal de copia colgado; mapeos de kernel por páginas físicas) | pruebas de host | no |
| este cambio (F1) | NVGRM: un registro de páginas soltado aún mapeado se libera (y desfija) con el último mapeo, ya no se pierde | prueba de host con ASan | no |
| `aa5d8f5d` | NVGRM: el registro de páginas soltado aún mapeado se libera con el último mapeo | prueba de host | no |
| `4962e250` | NVGA: traza de las capas grandes (fondo negro de Strata), sin cambio de comportamiento | leído | no |

Las herramientas de CUDA (`native/cuda/tools`) no van en el paquete del driver.

«Compilar paquete» en verde con todo hasta `c390853b`.

Segunda lectura (24-dic): nada que dé pantalla negra al arrancar ni pánico. Menores anotados, sin cambio:
- F2: con `c12be4df` un mapeo de kernel sin quitar retiene sus páginas (fuga, no fallo). Tras arrancar, buscar «live kernel mapping».
- F3: con las 8 plazas llenas la transacción sigue devolviendo NotReady. Se deja fuera a propósito: `pipe-full` es 0 en
  todos los registros, la familia no pasó de 8 transacciones sin completar (K1 12-11, una sola observación) y el arreglo
  obliga a rehacer el registro de transacciones en el camino de pantalla del arranque, que no se puede probar sin Mac. Si
  alguna vez `pipe-full` deja de ser 0, se arregla con una lista aparte para las descartadas.
- F4: `nvga_pres_release_all` va sin cerrojo; `present_finish` corre con el hilo de present ya retirado.
- F6: la búsqueda lineal de `lt_slot` cuesta CPU con más de 16k objetos.

Riesgos a mirar:
- Liberar un cliente con su device ya no da `EBUSY`: afecta a cualquier app que lo haga (libcuda); el ICD de Vulkan libera antes el device y no cambia.
- Con HDR, la gemela oculta es la de 1080p a 60 Hz: a 60 Hz puede no poderse activar HDR.
- Las temporizaciones de macOS ya no llevan la marca de modo por omisión; la lleva el modo nativo.
- La tabla nueva se recorre en orden: con decenas de miles de objetos cada alta tarda más.

## Al volver al Mac

1. **Reconectar** las dos carpetas (`claude remote-control` en `~/xnu-nvg` y en `~/xnu-nvg-work`). Los registros de los cierres de Brave y Terminal (23-dic ~21:41) los recoge, solo lectura, el hilo «Averiguar por qué se cerraron Brave y Terminal», cuanto antes porque el sistema los borra. Sin `git pull` en `~/xnu-nvg`: ese clon es anterior a la reescritura del historial del 22-dic y traería de vuelta lo borrado. Si hace falta `k1-results/reinicio24-cierres/recoger.sh`, se baja suelto a una carpeta aparte.
   Hecho (24-dic): los registros están en `k1-results/reinicio24-cierres`. Fue una copia corrompida en RAM de un bloque de la caché dyld (21:27, antes de la tanda); el bloque del disco se lee bien. Causa sin saber: el driver (proceso de Basalt cortado mientras fijaba RAM, en revisión) o la memoria física.
   Revisión del código ([AUDITORIA-MEMORIA-GPU.md](AUDITORIA-MEMORIA-GPU.md) y una segunda lectura): causa no demostrada; `c12be4df` cierra dos huecos (H1, H2). Prueba de RAM por CPU en el Mac sin errores (4 GB, 600 s; no la descarta).
   **No compilar ni instalar en el Mac hasta el diagnóstico de RAM en Windows** (una RAM mala puede estropear el paquete). Hasta entonces, ni modelos grandes ni CUDA/Basalt.
   Ya pasó antes: `system_profiler`, 18-dic 01:56 y 02:11 (hora del Mac), mismo «FS pagein error: 94» en otra página (`0x7ff816268111`, `libsystem_kernel`) y en otro arranque. Basalt no puede ser la única causa.
2. **Tanda completa en reinicio24** (unos 4 min, con cerrojo, sin apagar la pantalla). No se sabe si la del 23-dic llegó a empezar.
3. **Empaquetar**, solo después de 1 y 2 y si no sale nada nuevo que arreglar:
   Antes, comprobar que `wt-diario` no cuelga del clon antiguo.
   `tools/reinicio.sh compilar reinicio25 reinicio24 f150e897`, sondas, `vramgate` y `~/Desktop/volver24.command`.

Instalar lo decide Isaac:
`~/xnu-nvg-work/wt-diario/tools/reinicio.sh instalar reinicio25 reinicio24 hdr` (vuelta: el mismo con `vuelta`).

## Comprobaciones al arrancar, en orden

1. Hashes, boot-args (`nvgfbhdr=1`), Xid, pánicos, caídas de WindowServer y `hash_mismatch` (volver a mirarlo tras la primera carga grande).
2. Ajustes → Pantallas carga con HDR; HDR a 99 Hz y a 60 Hz; cambiar de Hz y volver.
3. Tanda completa con `NVG_TANDA_NO_DPMS=1`.
4. Ritmo de «0.6.38 … se vuelve a subir» como en reinicio24.
5. Strata abierta en frío; si sale el fondo negro, sin cerrarla: `sudo sysctl debug.nvga_dumpsurf=1` y guardar las líneas `NVGA: diag layer` y `dumpsurf`.
6. Clic derecho en Brave y Terminal (solo con los registros del paso 1 ya analizados).
7. No Man's Sky con MetalFX, con el sí de Isaac: entra al mundo sin `ENOSPC`.
8. Vídeo y gamma.

Siguen apagados o sin probar: HiDPI, audio HDMI, `debug.nvga_seedorder`.
