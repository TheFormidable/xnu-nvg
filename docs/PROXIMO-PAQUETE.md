# Próximo paquete: reinicio26, instalado; en comprobación

Base instalada: reinicio25 (`b86ce3c4`). reinicio26 está en `build/reinicio26-usb` del Mac (compilado con `48e00624`, 24-dic, sin GPU; 33/33 en SHA256SUMS; registro en `k1-results/reinicio26-pre`). No está instalado.

## Comprobado en reinicio26 (24-dic, `k1-results/reinicio26-post`)

- Arranque limpio: 0 Xid, 0 `hash_mismatch`, 0 pánicos; `ramhash` «MAL: 0» con `revcpu=0`.
- **Falla** Pantallas con HDR: la copia HDR10 se rechaza, pero ningún modo lleva Default (0x4).
- **Falla** la sonda `mpslanczos`: la reflexión de samplers (`--info-local`) rechaza el imageblock explícito antes de traducirlo.
- `xnvg ajustes` mostraba mal tres líneas en bash 3.2 (arreglado en `tools/xnvg`).
- Tanda completa: 82 PASS, 1 FAIL (`mpslanczos`), 12 SKIP. `test_core.sh` PASS.
- Pantalla apagada y encendida 3/3, gamma por CoreGraphics (la tabla de la tarjeta sigue apagada sin `nvgfbgamma=1`), vídeo H.264 y HEVC en QuickTime, 99 → 60 → 99 Hz: PASS, 0 Xid, 0 `hash_mismatch`, WindowServer sin reiniciarse.
- **Por investigar:** convertir a HEVC con `avconvert` falla al 0 % (-11800 / -16103) justo tras registrarse el codificador HEVC de NVGVideo.
- **Audio HDMI: funciona** (4 pasos de `tools/pruebas/audio.sh` sin cuelgue; se oyó por el monitor).
- Para el paquete siguiente también: `436d44b7` (audio encendido por defecto: `instalar` añade un LaunchDaemon que da los 4 pasos tras iniciar sesión y no reintenta tras un cuelgue; `nvgaudio=0` lo apaga). Validar con `tail /Library/Logs/xnvg-audio.log` y sonido; dormir con audio solo con Isaac.
- Recuperación de la GPU: **prueba no válida** (`k1-results/reinicio26-post/recuperacion`): el cierre de sesión no reinició WindowServer, así que nunca leyó `NVG_RECOVER=1`. Aparte: sin recuperación (el defecto), un Xid en WindowServer deja la pantalla negra hasta que muere el loginwindow viejo (unos 7 min). Repetir con el guion arreglado.
- Para el paquete siguiente también: `602f5baa` (`recuperacion.sh activar` reinicia el Mac y `probar` se niega si WindowServer no leyó `NVG_RECOVER`). Sigue sin arreglo la sesión colgada tras un Xid con la recuperación apagada.
- Para el paquete siguiente también: `303810d1` (air2nvvm, `mpslanczos`; CI en verde). Validar con la sonda de la tanda 50 → «MPSLANCZOS PASS».
- Dormir y despertar (`k1-results/reinicio26-post/sueno`): 2 reposos S3 registrados (Isaac hizo 3; uno no llegó a S3), GPU bien las dos veces (0 Xid, mismo WindowServer). El ratón USB no volvió solo la primera vez y sí la segunda (XHCI de AMD, no el driver). NVGA llena el registro con «diag: CPU write of a tile not uploaded again».
- Para el paquete siguiente también: `79fc0ed` (codificador HEVC, `avconvert` -16103; causa probable, no demostrada). Repetir `avconvert` con PresetHEVC1920x1080 y, si falla, guardar el registro de `org.xnu-nvg.nvgvideo`.
- Para el paquete siguiente: `6f6a6b7d` (NVGFB: la copia HDR10 del modo nativo se lista en lugar del modo 1 y lleva Default). Sin validar: con `hdr`, Pantallas debe cargar y 1080p60 no verse lavado.

## Instalar y volver (con la USB puesta)

```sh
~/xnu-nvg-work/wt-diario/tools/reinicio.sh instalar reinicio26 reinicio25 hdr
```

Volver a reinicio25 (o `~/Desktop/volver25.command`):

```sh
~/xnu-nvg-work/wt-diario/tools/reinicio.sh instalar reinicio26 reinicio25 vuelta
```

## Qué lleva

- reinicio25 arrancado (24-dic 04:45 local): Ajustes → Pantallas sigue sin cargar con HDR (`k1-results/reinicio25-post`). CoreDisplay instala la copia HDR10 del modo nativo (1080p60), le pone la marca de predeterminado y CoreGraphics no la lista.
- NVGFB: `validateDetailedTiming` rechaza solo esa copia HDR10 (nunca la temporización SDR) y lo anota en el registro. Prueba de host `test_dtrot` y compilación de macOS en verde (`812ae2d0`). **Hipótesis sin validar**: se comprueba tras el reinicio (Pantallas carga; registro «HDR10 copy of the native mode refused»). Puede quitar HDR a 60 Hz.
- Mientras tanto, sin HDR Pantallas carga (`sinpantalla`).
- reinicio26 con HDR: Pantallas seguía sin cargar (ningún modo con Default, `k1-results/reinicio26-post`). NVGFB ya no rechaza la copia HDR10 del modo nativo: la lista EN LUGAR del modo simple y le pone Default (como la referencia). Sin `hdr` no cambia nada. Prueba de host y sintaxis en verde; **hipótesis sin validar** (Pantallas carga; mirar que la imagen a 1080p60 no salga lavada).
- NVGFB: en un escritorio HiDPI el cursor de hardware se escala (tamaño, punto activo y posición) al raster, como la referencia (#759). Sin HiDPI no cambia nada. Prueba de host `test_gc`; sin validar en pantalla (en 1080p solo con `hidpi`: mirar el tamaño del puntero y que el clic caiga donde apunta).
- Instalar con `hdr` y sin `hidpi`. Audio HDMI: `tools/reinicio.sh instalar` deja `tools/install/nvg-audio.sh`, que lo enciende solo unos 30 s después de iniciar sesión. Comprobar: `tail /Library/Logs/xnvg-audio.log` → «audio HDMI encendido» y sonido por el monitor. Si el Mac se cuelga al encenderlo, no lo reintenta.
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

## Al arrancar, en orden

1. En otra ventana: `~/xnu-nvg-work/wt-diario/tools/ramhash/vigilar.sh 120`.
2. Base: hashes, boot-args (`nvgfbhdr=1`, `revcpu=0`), Xid, pánicos, `hash_mismatch`, «live kernel mapping» (en reinicio25: 64, todas al arrancar).
3. Ajustes → Pantallas con HDR.
4. Tanda completa (`NVG_TANDA_NO_DPMS=1`, con cerrojo), incluida la sonda `mpslanczos`.
5. Solo con Isaac delante: dormir y despertar (también con el audio HDMI), recuperación de la GPU. No Man's Sky con MetalFX con su sí.

Siguen apagados o sin probar: HiDPI, `debug.nvga_seedorder`. CUDA y Basalt en pausa.

## Probado en reinicio25 (24-dic)

- Tanda completa: 82 PASS, 0 FAIL, 12 SKIP.
- CUDA: ejemplo y `test-backend-ops` (24832/24832) PASS, 0 `hash_mismatch`, 0 Xid.
- Carga grande en reinicio25: **PASS parcial**, 9,9 GB (5,5 en RAM), cierre normal, 0 `hash_mismatch`, 0 Xid. Sin probar: ~16 GB y el corte a media carga, que es lo que precedió al fallo del 23-dic.

## Corrupción de RAM del 23-dic

**Causa hallada** (`a76f6f9`, `docs/AUDITORIA-MEMORIA-GPU.md`): no es el driver ni la RAM. RestrictEvents (`revcpu=1`, nombre de la CPU) escribe en una página cargada de `dyld_shared_cache_x86_64h` (+`0xe5bc000`). Isaac dijo sí (24-dic): `tools/reinicio.sh instalar` pone `revcpu=0` en los boot-args de la USB (también con «vuelta»). Validar: `tools/ramhash/vigilar.sh 120`, abrir «Acerca de este Mac» y `system_profiler`; todo «MAL: 0».
