# Próximo paquete: reinicio25, empaquetado sin instalar

> **24-dic 09:51Z:** reinicio25 se instaló y arrancó (tanda 82/0/12, 0 Xid). Vigente desde aquí: «Para el paquete siguiente (reinicio26)».

Base: reinicio24 (`f150e897`), instalado. reinicio25 está en `build/reinicio25-usb` del Mac (commit `b86ce3c4`, 24-dic, sin sondas en GPU; hashes en `k1-results/reinicio25-pre`). Nada de esto está instalado.

## Para el paquete siguiente (reinicio26)

- reinicio25 arrancado (24-dic 04:45 local): Ajustes → Pantallas sigue sin cargar con HDR (`k1-results/reinicio25-post`). CoreDisplay instala la copia HDR10 del modo nativo (1080p60), le pone la marca de predeterminado y CoreGraphics no la lista.
- NVGFB: `validateDetailedTiming` rechaza solo esa copia HDR10 (nunca la temporización SDR) y lo anota en el registro. Prueba de host `test_dtrot` y compilación de macOS en verde (`812ae2d0`). **Hipótesis sin validar**: se comprueba tras el reinicio (Pantallas carga; registro «HDR10 copy of the native mode refused»). Puede quitar HDR a 60 Hz.
- Mientras tanto, sin HDR Pantallas carga (`sinpantalla`).
- NVGFB: en un escritorio HiDPI el cursor de hardware se escala (tamaño, punto activo y posición) al raster, como la referencia (#759). Sin HiDPI no cambia nada. Prueba de host `test_gc`; sin validar en pantalla (en 1080p solo con `hidpi`: mirar el tamaño del puntero y que el clic caiga donde apunta).
- Instalar con `hdr` y sin `hidpi`. Audio HDMI (NMHDA, el de la base): solo con Isaac delante y por pasos con `tools/pruebas/audio.sh`; ya colgó el Mac una vez.
- Dormir y despertar (`d0aa5a32`, `98de374a`): XnuNvgRM y NVGAccelerator deben entrar recompilados juntos (`compilar` ya lo hace). Pruebas de host en verde, sin validar físicamente. Prueba con Isaac delante: `docs/DORMIR-REVISION.md`, «Prueba en el Mac».
- Troceo de NVGA y NVGFB en `.inc` (`4ff449eb`, `bae89de4`), sin cambio de conducta: validar con arranque y Pantallas como antes.
- Captura sin cerrojo (A1): sigue apagada; se valida con el boot-arg `nvgapounlocked=1` y `tools/tanda/38-acc-captura.sh`.
- Detector de RAM dañada (`f06cbdf`, `tools/ramhash`; solo lee, sin GPU ni sudo): nada más arrancar, en otra ventana, `tools/ramhash/vigilar.sh 120` durante todas las pruebas. Bien: «MAL: 0» en cada pasada. Si se para con «MAL: entre A y B»: parar las pruebas, copiar la carpeta que imprime antes de reiniciar y pasarla al hilo de la RAM.
- Recuperación de la GPU (`bfef4c0e`, NVG_GATE): `metal/core/test_core.sh`; en tarjeta se valida al probar la recuperación, con Isaac delante.
- Safari (`37d128be`, método 264): `sudo metal/install/nvgmetal_safari.sh install` y abrir una página WebGL. Pide Filesystem Protections apagadas: opcional y aparte, lo decide Isaac.
- Fuera de este paquete: aviso de sincronización en `test_pkg_textures` (lo mira NVGMetal) y limpieza PC2/PC10/PC11.
- UVM (`173d45c3`, en XnuNvgRM): retiene las páginas de los semáforos de CUDA mientras estén mapeadas. Pruebas de host en verde, sin validar físicamente; se valida con el ejemplo de CUDA y `test-backend-ops` cuando CUDA salga de la pausa (0 Xid, sin avisos «ukc:»).
- Imageblocks explícitos en kernels (`3c3c0bf8` + `1ba34f8d`, air2nvvm, S11): el resto de shaders traduce byte a byte igual. CI en verde, sin validar físicamente; validar con la sonda `mpslanczos` de la tanda 50 → «MPSLANCZOS PASS» (si falla, la línea del registro de NVGMetal al hilo de Metal).
- Lista del driver cerrada en `1ba34f8d` (24-dic 21:05Z).

## Probado en reinicio25 (24-dic)

- Tanda completa: 82 PASS, 0 FAIL, 12 SKIP.
- CUDA: ejemplo y `test-backend-ops` (24832/24832) PASS, 0 `hash_mismatch`, 0 Xid.
- Carga grande en reinicio25: **PASS parcial**, 9,9 GB (5,5 en RAM), cierre normal, 0 `hash_mismatch`, 0 Xid. Sin probar: ~16 GB y el corte a media carga, que es lo que precedió al fallo del 23-dic.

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
| `aa5d8f5d` (F1) | NVGRM: un registro de páginas soltado aún mapeado se libera (y desfija) con el último mapeo, ya no se pierde | prueba de host con ASan | no |
| `4962e250` | NVGA: traza de las capas grandes (fondo negro de Strata), sin cambio de comportamiento | leído | no |

Las herramientas de CUDA (`native/cuda/tools`) no van en el paquete del driver.

«Compilar paquete» en verde con todo hasta `aa5d8f5d`.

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

## Estado de la corrupción de RAM (24-dic)

**Causa hallada** (`a76f6f9`, `docs/AUDITORIA-MEMORIA-GPU.md`): no es el driver ni la RAM. RestrictEvents (`revcpu=1`, nombre de la CPU) escribe en una página cargada de `dyld_shared_cache_x86_64h` (+`0xe5bc000`). Lo de debajo es el estado anterior. Isaac dijo sí (24-dic): `tools/reinicio.sh instalar` pone `revcpu=0` en los boot-args de la USB (también con «vuelta»). Validar: `tools/ramhash/vigilar.sh 120`, abrir «Acerca de este Mac» y `system_profiler`; todo «MAL: 0».

- Cierres de Brave y Terminal (23-dic): copia corrompida en RAM de un bloque de la caché dyld desde las 21:27:23, antes de la tanda; el bloque del disco se lee bien. Registros en `k1-results/reinicio24-cierres`.
- Ya pasó el 18-dic (01:56 y 02:11, `system_profiler`, otra página y otro arranque): Basalt no puede ser la única causa.
- Diagnóstico de memoria de Windows (24-dic 08:24): sin errores (no consta que fuera la prueba Extendida). Prueba por CPU en el Mac: sin errores (4 GB, 600 s). No descartan la RAM, pero ya no frenan el paquete.
- El driver es el sospechoso principal, sin causa demostrada ([AUDITORIA-MEMORIA-GPU.md](AUDITORIA-MEMORIA-GPU.md)). `c12be4df` y `aa5d8f5d` cierran huecos encontrados.

## Al volver al Mac

1. **`hash_mismatch` en ese arranque**, solo lectura. Si sale, parar y avisar:
   `log show --last boot --predicate 'eventMessage CONTAINS "hash_mismatch"' | tail -3`
2. **Empaquetar** sobre reinicio24 (`f150e897`), sin GPU y sin instalar, desde `wt-diario`. Nunca `git pull` en `~/xnu-nvg`: ese clon es anterior a la reescritura del historial del 22-dic.
   `git fetch origin claude/nvga-24H241 && git checkout --detach origin/claude/nvga-24H241 && tools/reinicio.sh compilar reinicio25 reinicio24 f150e897`
3. Comprobar hashes (`SHA256SUMS` de `build/reinicio25-usb`) y que `build/reinicio24-usb` sigue completo para volver.
4. **No instalar**: dar a Isaac los dos comandos.
   - Instalar: `~/xnu-nvg-work/wt-diario/tools/reinicio.sh instalar reinicio25 reinicio24 hdr`
   - Volver: `~/xnu-nvg-work/wt-diario/tools/reinicio.sh instalar reinicio25 reinicio24 vuelta` (vuelve sin HDR ni HiDPI)

No se corre la tanda completa sobre reinicio24: va sobre reinicio25.

## Comprobaciones de reinicio25, en orden

Durante todas las pruebas se vigilan `hash_mismatch` y «live kernel mapping»; si sale un `hash_mismatch`, parar y avisar:
`log show --last boot --predicate 'eventMessage CONTAINS "hash_mismatch" OR eventMessage CONTAINS "live kernel mapping"' | tail -20`

1. **Base:** hashes, boot-args (`nvgfbhdr=1`), Xid, pánicos, caídas de WindowServer, `hash_mismatch` y «pages freed with … live kernel mapping(s)» (con reinicio24 salieron 64, todas al arrancar).
2. **Pantallas con HDR:** Ajustes carga; HDR a 99 Hz y a 60 Hz; cambiar de Hz y volver.
3. **Tanda completa** (`NVG_TANDA_NO_DPMS=1`, unos 4 min, con cerrojo). Después:
   - ritmo de «0.6.38 … se vuelve a subir» como en reinicio24;
   - Strata abierta en frío; si sale el fondo negro, sin cerrarla: `sudo sysctl debug.nvga_dumpsurf=1` y guardar las líneas `NVGA: diag layer` y `dumpsurf`;
   - clic derecho en Brave y Terminal; vídeo y gamma.
4. **CUDA.**
5. **No Man's Sky** con MetalFX, con el sí de Isaac: entra al mundo sin `ENOSPC`.
6. **Carga grande de RAM fijada**, al final, con Isaac delante y vigilando `hash_mismatch`. `tools/ramguard` no se lanza en el Mac.

Siguen apagados o sin probar: HiDPI, audio HDMI, `debug.nvga_seedorder`.
