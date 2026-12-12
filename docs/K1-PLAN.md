# Plan único del próximo K1 (11-dic 2026)

Objetivo (Isaac, 19:00Z): comprobar **todos** los pendientes de [PENDIENTES.md](PENDIENTES.md) en **un solo reinicio** (APFS sufre con los apagados forzados: reiniciar desde el menú Apple, nunca con el botón).
Rama `claude/nvga-24H241`. Los comandos de compilación los ejecuta el hilo del Mac ("Integrar trabajo de ChatGPT en main", `~/xnu-nvg`); los de instalación y prueba los lanza Isaac. Todo es copiar y pegar.

## Fase A · Desde el disco normal (antes del K1)

**A1. Compilar**: **HECHO** (11-dic 14:30 hora del Mac, HEAD con 1b5f924, el arreglo de alineación 256 y el hazard tracker; solo CPU). Si hay que repetirlo, estos son los comandos verificados (el tercero necesita el segundo argumento `build`; el `git pull` solo si la rama avanzó):

```bash
cd /Users/ike/xnu-nvg && git pull --no-edit origin claude/nvga-24H241 \
&& bash kernel/accel/kext/build_kext.sh vendor-local/ogkm620 build/nvga-k1plan2 \
&& bash kernel/nvgfb/build_kext.sh target vendor-local/ogkm620 build/nvgfb-k1plan2 \
&& bash metal/frontal/build_macos.sh build/nvgmetal-k1plan2 && bash metal/install/make_bundle.sh build/nvgmetal-k1plan2 build
```

Salidas ya hechas: `build/nvga-k1plan2` (NVGA, vtables 0 errores, host_check PASS), `build/nvgfb-k1plan2/target/NVGFramebuffer.kext` (0.1.8, kmutil resuelve todos los símbolos, pruebas host nvgfb PASS), `build/nvgmetal-k1plan2/install/NVGMetal.bundle` (frontal 082ba8c9, `nvgmetal_install.sh check` PASS; `test_exec` con ASan 3214 comprobaciones, 0 fallos).

**A2. Instalar** (Isaac, con sudo, uno detrás de otro; cada uno guarda copia y se puede deshacer):

```bash
sudo /Users/ike/xnu-nvg/kernel/accel/kext/install_auxkc.sh install /Users/ike/xnu-nvg/build/nvga-k1plan2
sudo bash /Users/ike/xnu-nvg/kernel/nvgfb/mac/aux_nvgfb.sh install /Users/ike/xnu-nvg/build/nvgfb-k1plan2/target/NVGFramebuffer.kext
sudo /Users/ike/xnu-nvg/metal/install/nvgmetal_install.sh install /Users/ike/xnu-nvg/build/nvgmetal-k1plan2/install/NVGMetal.bundle
```

Comprobación (sin sudo), debe decir el bundle nuevo y ningún `STOP`: `/Users/ike/xnu-nvg/metal/install/nvgmetal_install.sh status`

**A3. Boot-args del stick K1** (los de siempre más lo de paridad): `-v nvgfbearly=1 nvgahold=1 nvgfbgamma=1 nvgfbvrr=1`. **No** `nvgpatwc=1` todavía (solo si la lectura de `xnvg-pat` dice UC-). El stick debe ser `k1uvm-acc` (RMP #100).

**Boot-args mínimos (11-dic, desde que NVGA/NVGFB se compilen con este cambio):** basta `-v keepsyms=1 debug=0x100 xnvg=1 xnvgcrumb=1` (+ `nvgfbgamma=1` solo para la prueba B5). `xnvg>=1` ya enciende NVGA, NVGAccelerator y NVGFB; `nvgfbearly`, `nvgahold` y `nvgadesk` son ahora el comportamiento por defecto. Interruptores de emergencia: `nvga=0`, `nvgaccel=0`, `nvgfb=0`, `nvgfbearly=0`, `nvgahold=0`, `nvgadesk=0`. `nvgfbvrr` ya no hace falta (el MP242L no tiene VRR). NVGMetal con #189 (F2F y 11 opcodes más, diagnóstico de NVuc 23 y MetalFX), rehecho 11-dic 17:20 en `build/nvgmetal-k1plan2`: mismo comando de instalación de NVGMetal. Prueba en el próximo K1, desde Terminal y sin sudo: `cd /Users/ike/nullmoth-claude/k1/metaltest-src && mkdir -p /tmp/nvuc && NVG_S3_DUMP_REFUSED=/tmp/nvuc ./build/MetalTest --libs "$PWD/build" --tests-only --only math_precision,int64_math,dispatch_nonuniform_shapes,texture_buffer_offsets,tessellation_quad`, y subir los `.nvuc` de `/tmp/nvuc` a `k1-results/` (MetalFX aborta el proceso entero: no ponerlo en `--only`).

NVGRM del stick (11-dic 22:55): el XnuNvgRM del stick (UUID A10E3445, del 10-dic) no lleva la lectura de PAT ni de PCIe (#182/#183), por eso `xnvg-pat` y `xnvg-pcie` no salían en ioreg. Además #183 no compilaba con el SDK 26.2: `findPCICapability` toma un `UInt8 *`, no un `IOByteCount *`; corregido en `kernel/xnu/kpi/nvxnu_service.cpp`. Build: `bash kernel/k1/build_kext.sh vendor-local/ogkm620 build/nvgrm-k1plan3 --uvm` (UUID 39A95089). Se copia al stick (`/Volumes/EFI/EFI/OC/Kexts/XnuNvgRM.kext`, copia de seguridad `XnuNvgRM.kext.before-pat`). El próximo K1 debe mostrar `xnvg-pat`, `xnvg-pat-wc`, `xnvg-pcie` y `xnvg-pcie-narrow` en ioreg y las líneas `XnuNvgRM: page attribute table ...` / `PCIe link ...` en el log; `nvgpatwc=1` solo si `xnvg-pat` dice UC-.

Lectura K1 11-dic 23:09 (NVGRM 39A95089): `xnvg-pat` = `0x0007010600070106`, entradas 6 y 2 en UC- (fix-PAT de AMD): los mapeos write-combined son uncached-minus, un store a la vez por BAR1. `xnvg-pcie` = x8 8.0 GT/s, la tarjeta admite x16 32.0 GT/s ("below capability"; el Ryzen 5 5500 es PCIe 3.0, o sea que el 8.0 GT/s es el techo de la plataforma, pero x8 en vez de x16 es de la ranura/BIOS). Por el plan, B10 (`nvgpatwc=1`) pasa a ser pertinente. Datos: `k1-results/pat-pcie-20261211/ioreg.txt`.

NVGA 0.6.29 (11-dic 22:35): el cambio de Hz del K1 de las 22:03 (0.6.28) volvió a colgar WindowServer (`.spin` 22:03:53: `display_change_handler → displayModeWillChange → finishTransactionQueue → transaction_queue_idle_gated`, igual que antes). El log sí sobrevivió: `mode change, 0 pending and 1 queued completed` a las 22:03:02.765 y 300 ms después `IOAccelDisplayPipeTransaction time out ... pendingTransaction ID=758, isTransactionComplete()=0, submittedReturn=0xe0014042` (el `0xe0014042` es lo que la familia devuelve cuando el retorno guardado es 0, o sea performTransaction respondió éxito). Es decir: la transacción 758, el cuadro de reconfiguración del propio WindowServer, llegó a `performTransaction` *después* de vaciar la cola y se quedó REC_PENDING para `ps_run`, que necesita el lock de la familia que la espera. El fork no lo sufre porque `performTransaction` voltea dentro de la llamada. Ahora `displayModeWillChange` abre una ventana de 5 s (hasta `displayModeDidChange`) en la que `performTransaction` completa la transacción dentro de la llamada sin voltearla. Línea de log esperada: la misma de 0.6.27/0.6.28 (`mode change, N pending and M queued ...`).

NVGA 0.6.28 + NVGFB 0.1.11 (11-dic 22:20): el K1 de las 21:50 (0.6.27) entró en pánico a los 65 s: `thread_call group 'high' reached max thread cap (500): blocked: 499`. Un thread call que ya corre se vuelve a encolar en otro hilo con `thread_call_enter`: con `vblFire` o `pollFire` bloqueados detrás de un gate ajeno, cada vblank (60/s) aparcaba un hilo más. NVGFB 0.1.11 deja una sola de cada a la vez (el vblank que encuentra la anterior corriendo se descarta; `vbl-dropped` y `poll-dropped` en `nvgfb-flips`), así que un bloqueo ya no acaba en pánico. NVGA 0.6.28 además envía la señal `signalTransactionInterrupt` de la pipe desde `displayModeWillChange` (sin ella la cola de la familia no despierta). La causa del bloqueo de los 57 s no está leída: el log de ese arranque se perdió; si vuelve a colgarse WindowServer, el `.spin` (se escribe antes del pánico a los 120 s) la dará. Instalar NVGA, NVGFB y NVGMetal con un solo comando (ver el hilo).

NVGA 0.6.27 + NVGMetal con #192/#193 (dispatch troceado, F64, int64, texel buffers, pb48 con 20 variantes), rehechos en `build/nvga-k1plan2` y `build/nvgmetal-k1plan2`. Pánico del K1 de las 18:10 al cambiar los Hz (watchdog de WindowServer a los 120 s): el hilo principal de WindowServer, en `display_change_handler` -> `IOAccelDisplayPipe::displayModeWillChange` -> `finishTransactionQueue` -> `transaction_queue_idle_gated`, duerme con el lock de la familia hasta que todas las transacciones de la pipe se den por completas; las de NVGA las completa `ps_run`, que necesita ese mismo lock (también esperaban el cliente de usuario y la llamada de hilo). El fork no lo sufre porque su `performTransaction` hace el flip dentro de la llamada. 0.6.27 sobrescribe `NVGADisplayPipe::displayModeWillChange` (slot 269): completa las transacciones pendientes y en cola de esa pipe sin esperar su scan-out y llama a la de la familia; deja `NVGA: pipe: mode change, N pending and M queued transactions completed without waiting` en el log. Prueba B4: cambiar los Hz 85 -> 60 -> 85 y mirar esa línea; sin pánico. Instalar los dos con un solo comando (ver abajo en este plan o en el hilo).

NVGA 0.6.26 (`build/nvga-k1plan2`, 11-dic 18:00): el K1 de las 17:35 con la 0.6.24 siguió con ~30 page-on/s (306 en 10 s, 17,5 MiB cada uno) con el escritorio quieto. El fork decide con la semilla del IOSurface (`IOSurfaceGetSeed`, tag = semilla de su última escritura): un lock de solo lectura no la mueve (comprobado en este Mac: 3 locks de lectura, semilla 0; 3 de escritura, semilla 3). NVGA comparaba además `+0x10` (cuenta cualquier unlockSurface) y, con la ruta CPU de NVGMetal bloqueando en lectura cada fotograma, subía la superficie entera cada vez. Ahora, por defecto y sin boot-arg, solo mira `+0xc` (la semilla) y absorbe el incremento de su propio `setCurrent`. Se ve en `nvga-copy-stats` (`page-on-calls` debe bajar a casi 0 con el escritorio quieto) y en `nvga-slots`: `cache: only +0x10 moved (an unlock), no page-on` cuenta los que ya no se suben. Instalar: el mismo comando de NVGA de arriba. Si algo no refresca (B3), es la primera sospecha: una escritura de CPU que solo moviera `+0x10`.

Teselación (12-dic, #198 y #199; sin validar en GPU, apagada por defecto): `NVG_TESSELLATION=1` activa tessellationShader y ensancha el layout gráfico (banda del set 0 de vértice, heap y push con TESS_CONTROL|TESS_EVAL; huella nueva, sin reglas hasta medirla). **Próximo K1, después de `tools/k1_metaltest.sh`: `tools/k1_oracles.sh`** corre ahora **pb50** (`--widened`: el oráculo gráfico y de cómputo normal sobre ese layout; da las reglas de los modelos 0 y 4) y **pb51** (`--widened-tess`: los 20 pipelines de pb48 más `tq_r`, `tt_r`, `ti_r`, `tq_rx`, con textura, sampler, heap, buffer por tabla en la etapa de evaluación y la dirección de factores por push r10/r11; da las reglas de los modelos 1 y 2). pb48 y pb49 ya están decodificados (`PB48=1`/`PB49=1` los repiten). Deja `pb50.tar.xz` y `pb51.tar.xz` en `k1-results/oracles-<fecha>/`. El núcleo de render ya hace `drawPatches` (PATCH_LIST, factores half y escala por push 8/10/11) y pasa `test_tess` en lavapipe. **Lo que falta y depende de esos datos**: reglas del layout ancho (derive_resolved.py), el TCS y el VS de paso generados por air2nvvm (el TCS lee el factor half de la dirección del push; verificar contra el IR del propio driver, pb48 `002-1`/`003-0`), `nvg_s3_tess_pipeline` (VS+TCS+TES+FS; claves donadas por contenido: la del TES difiere por variante) y el frontal `NVGMTLRender.m` (dominio, partición, paso del factor, `drawPatches`; sin compilar en la nube).
Oráculo pb49 (atómicos): `tools/k1_oracles.sh` corre también `pb-oracle-run.sh pb49 --atomics` (52 shaders `a_<sh|bf>_<op>_<u|n>`: add, imin, imax, umin, umax, and, or, xor, xchg, cas y las variantes int, en memoria compartida y buffer, con resultado usado o ignorado). Deja `pb49.tar.xz`; en la nube `python3 research/nvvm_graphics/tools/atomic_ops.py <dir pb49>` imprime las palabras `nv.glv.atomic_p1_i/p3_i` que escribe el propio driver. Sin tocar air2nvvm hasta tener esas palabras.

K1 11-dic 22:45 llevado al código (sin validar en GPU): atómicos de threadgroup completos (pb49: 10 ops en air2nvvm), opcodes de math_precision (0xe2a DSETP, 0xd10, 0x2bf, 0x3a9) y estados de teselación (pb48). **Para el próximo K1: reconstruir también NVGRM** (`kernel/k1/build_kext.sh`): `xnvg-pat` y `xnvg-pcie` no salieron en `k1_collect` porque el NVGRM instalado es anterior a #182/#183 (el código está en `nvxnu_service.cpp`; `nvgpatwc` no hace falta). `poll-dropped`=228 de 151 733 vblanks es la guarda de reentrada del sondeo de flips (un sondeo ya pendiente absorbe el aviso): todos los flips terminaron (enviados = completados = 34 335, 0 abandonos), no es un fallo. `gamma-commits`=0 con `nvgfbgamma=1`: nadie escribió gamma (la prueba B5 la escribe con `nvgfbgamma` + un cambio de brillo).

NVGMetal con #193 (texel buffers + pb48 con variantes; sin validar en GPU): `tools/k1_metaltest.sh` ya lleva `NVG_TEXEL_BUFFER=1` (texture_buffer_offsets corre sobre el layout mutable; si aparece un fallo de pipeline o de dispositivo, la causa es esa bandera) y `tools/k1_oracles.sh` ahora corre solo pb48 con 20 pipelines (240 s por defecto; `PB47=1` repite pb47). Un solo K1 cubre MetalTest + oráculos.

NVGMetal con #192 (resultados del K1 11-dic 17:37 llevados al código; sin validar en GPU): opcodes de doble precisión (DADD 0x229 y las demás formas, nvdisasm), secciones NVuc 23/55/58/83 en compute (int64), troceo de dispatch con más de 65535 grupos (el fallo real de `dispatch_nonuniform_shapes` era `bigGrid`), quitada la instrumentación de regiones. Vuelve a probar `tools/k1_metaltest.sh` (ya sin pasadas de regiones). Para `texture_buffer_offsets` y `tessellation_quad` aún no hay runtime: ver docs/PENDIENTES.md.

NVGMetal con #191 (oráculos pb47/pb48 y la bandera `NVG_DEV_PROBE`), rehecho 11-dic 17:35 en la misma ruta. En el K1, **después** de `tools/k1_metaltest.sh`: `tools/k1_oracles.sh` (sin sudo, sin kexts; pb47 `--texel` para `texture_buffer_offsets`, pb48 `--tess` para `tessellation_quad`). Deja `k1-results/oracles-<fecha>/pb47.tar.xz` y `pb48.tar.xz` para subir; los resultados detallados salen en `research/nvvm_graphics/pb/runs/pb4{7,8}-<fecha>/`. Hacen falta `s145/` y `vendor-local/Vulkan-Headers`, como en pb41.

NVGMetal con #190 (instrumentación de regiones de `dispatch_nonuniform_shapes`: `NVG_REGION_DEBUG`, `region_probe`), rehecho 11-dic 17:25 en la misma ruta. Con ese bundle instalado, `tools/k1_metaltest.sh` hace de una vez, sin sudo: las cinco pruebas con `NVG_S3_DUMP_REFUSED`, y `dispatch_nonuniform_shapes` sola tres veces (normal, `NVG_REGION_DEBUG=1`, `=2`); deja todo en `k1-results/metaltest-<fecha>/` para subir. **Oráculos pb47 (vista de buffer en el set 0) y pb48 (teselación)**, también sin sudo ni reinicio, después de `tools/k1_metaltest.sh` y con el mismo bundle: `tools/k1_oracles.sh` (recompilar antes `research/nvvm_graphics/pb/build_oracle_macos.sh`, que lo hace `pb-oracle-run.sh`). Hace `pb-oracle-run.sh pb47-<fecha> 90 --texel` y `pb48-<fecha> 90 --tess` con el hook de air2nvvm (LOWERDUMP) y deja `k1-results/oracles-<fecha>/pb47.tar.xz` y `pb48.tar.xz` para subir. pb47: set 0 (y set 1 de gráficos) con dos bandas texel nuevas (UNIFORM_TEXEL 256+n, STORAGE_TEXEL 320+n) y, por separado, con 32+n y 480+n como `VK_EXT_mutable_descriptor_type`; incluye una textura normal sobre la capa mutable (`tm_x`) para ver si sus palabras cambian. pb48: pipelines de quad y triángulo con vertex, control, evaluación y fragment sobre el layout de gráficos con las etapas de teselación; exporta el NVuc de cada etapa. Con eso, en la nube: `derive_resolved.py` y los `lower.txt` dan las palabras de cada layout (como pb41) y las secciones NVuc de TCS/TES.

NVGA 0.6.24 (`build/nvga-k1plan2`, rehecho 11-dic 17:10): arregla el page-on completo en cada fotograma. El propio `setCurrent` de NVGA suma al contador `+0xc` del IOSurface y NVGA lo leía como escritura de CPU: K1 de las 16:5x, 277 page-on en 10 s, 17,5 MiB cada uno, ~28/s, 6,5 ms cada uno. Ahora absorbe su propio incremento (`nvga_po_absorb_own`, solo si nada más se movió ni hubo un unlock de CPU). Se ve en `nvga-copy-stats`: `page-on-calls` debe bajar a casi 0 con el escritorio quieto; la ranura `cache: setCurrent's own counter bump absorbed` en `nvga-slots` debe subir. Instalar: el mismo comando de NVGA de arriba.

Los builds `*-k1plan2` (rehechos 11-dic 16:30 sobre 43588d97 + NVGA 0.6.23 + NVGFB 0.1.10 + NVGMetal con el gestor de memoria unificado, #186) **sí** llevan este cambio. Línea del stick desde entonces: `-nvkmsnosmooth amfi_get_out_of_my_way=0x1 ipc_control_port_options=0 -v keepsyms=1 debug=0x100 xnvg=1 xnvgcrumb=1 xnvgbar1=0x7c00000000 nvgace=1 nvgfbgamma=1` (copia anterior: `config.plist.before-minimal`). Si algún build viejo sigue instalado, esa línea no basta: hace falta la anterior.

**A4. Apagado limpio**: menú Apple → Reiniciar (o pedírselo al hilo del Mac), luego arrancar K1 desde el USB.

## Fase B · En K1 (pruebas, ~10 min con el escritorio puesto)

Antes de cada prueba **apunta la hora** (reloj de la barra). Cada fallo se busca luego por esa hora.

| # | Prueba | Qué esperar | Pendiente que cubre |
|---|---|---|---|
| B1 | Esperar 1 min con el escritorio quieto | WindowServer ~3 % CPU (`top -l 2 -n 5 -o cpu`); si ~300 % compone por software | PENDIENTES 0.2 |
| B2 | Abrir **Launchpad** 3 veces | WS no cae; sin `Xid` | 0.4 (arreglo 0c3e1a4 hazard tracker) |
| B3 | App de Claude: pedir una respuesta larga y mirar si se actualiza; abrir un menú de Finder y uno de otra app. **Si algo no refresca, anota la hora exacta y no cierres nada** | Se actualiza. Si no: la hora cruza con `log-ws.txt` y los rechazos de import | 0.1 |
| B4 | Ajustes → Pantallas: cambiar la tasa de refresco **una vez** (85 → 60 → 85) | Imagen vuelve. Si queda negra: esperar 20 s, no tocar nada, ejecutar C1 desde otra máquina por SSH o desde el hilo del Mac; salida de emergencia: desenchufar y volver a enchufar el HDMI | 0.3 |
| B5 | Night Shift (Centro de control → Pantalla), activar y quitar | La pantalla se calienta y vuelve; `gamma-commits` sube, `gamma-fails` = 0 | FBR gamma |
| B6 | Mover el ratón, pasar sobre ventanas y Dock | Cursor visible, sin parpadeo; `cursor-commits` sube, `cursor-fails` = 0 | FBR cursor |
| B7 | Abrir Centro de control y Safari/otra app con vídeo 30 s | Anotar si aparece `Xid 69`; Safari no usará GPU (sandbox) | 0.5, 13 |
| B8 | Si el sistema se cuelga o la ventana de cierre no termina: `sudo /Users/ike/xnu-nvg/tools/k1_collect.sh --spin 30` antes de forzar nada | Spindump con el detach de XnuNvgRM | RMP detach |
| B9 | Opcional (puerta de VRAM, solo app Metal desde Terminal, no WS): `NVG_VRAM_GATE=1 <app Metal que llene VRAM>` | Líneas `SPILLED ... soft VRAM gate`, sin -2 | MTL puerta |
| B10 | Opcional (solo si `xnvg-pat` dice UC-): segundo K1 con `nvgpatwc=1` | `entry 6 = WC (put back)` y subida a VRAM más rápida | RMP PAT |

## Fase C · Recoger todo (un comando)

Nada más iniciar sesión en K1 tras las pruebas (o justo tras el fallo, antes de reiniciar):

```bash
/Users/ike/xnu-nvg/tools/k1_collect.sh 45
```

Escribe `~/nullmoth-claude/k1/collect-<fecha>/summary.txt` y un `.tgz`: kexts cargados, propiedades de ioreg (`xnvg-pat`, `xnvg-pcie`, `nvg-hdr`, gamma/cursor/VRR, `pace-*`, `pipe-transactions`, flips), contadores del log (Xid, SPILLED, VRAM -2, rechazos de import, selectores que faltan, `stalling for detach`, pipe no encontrado, escritor atascado), informes de caída desde el arranque, CPU de WindowServer. Pegar `summary.txt` en el hilo; el resto lo leen los hilos desde el Mac.

## Fase D · Volver atrás (si sale negro o inestable)

```bash
sudo bash /Users/ike/xnu-nvg/kernel/nvgfb/mac/aux_nvgfb.sh install /Users/ike/xnu-nvg/build/nvgfb-017/target/NVGFramebuffer.kext   # NVGFB anterior que ya dio imagen
sudo /Users/ike/xnu-nvg/kernel/accel/kext/install_auxkc.sh install /Users/ike/xnu-nvg/build/nvga-0620                              # NVGA 0.6.20
sudo /Users/ike/xnu-nvg/metal/install/nvgmetal_install.sh restore                                                                 # NVGMetal anterior
```

Sin pantalla en K1: arrancar el disco normal (el arranque normal no se toca) y repetir C1 desde allí (el log persiste).

## Qué cambia respecto al último K1 (para leer los resultados)

- NVGMetal además: `minimumLinearTextureAlignment` responde ≥256 (el driver reserva filas en múltiplos de 128 y ignora el pitch explícito, `native/inproc/test_linear_pitch.c`): las superficies de CoreAnimation deberían entrar por importación exacta, y menos líneas `by the copy route` en el log (Chromium/Electron siguen con filas de 64 y copia). Además las superficies con filas que el driver no puede igualar (Chromium/Electron) van por la ruta de CPU como en el fork de NullMoth, no por la copia de GPU (`NVG_PRESENT_NO_COPY_ROUTE=0` la devuelve); la carpeta del bundle pasó a `nvgmetal-k1plan2`. Incluye 1b5f924 (P3 relee cuando solo la VRAM tiene lo nuevo).
- NVGFB 0.1.10 entrega el vblank siempre que haya un manejador registrado (como el fork, que ignora setInterruptState) y añade contadores de entrega del vblank en `nvgfb-flips` (`vbl-delivered`, `vbl-registers`, `vbl-state-changes`, `vbl-on`): si las apps dejan de refrescar, mirar si `vbl-delivered` sigue subiendo (K1 14:59: 4 flips en 5 min con WindowServer al 1 %, las apps no pedían cuadros).
- NVGA 0.6.23: `performTransaction` ya no toma ningún lock de la familia (como el del fork): anota la transacción (`REC_PENDING`) y el work loop la mete en el núcleo bajo el lock (K1 16:03 con `nvgace=1`: interbloqueo NVGADisplayPipe ↔ NVGAccelerator, pánico por el watchdog de WindowServer). Sigue publicando `nvga-copy-stats` (0.6.21).
- Abierto: todos los procesos con GPU despiertan la CPU ~1250 veces/s (`caught waking the CPU` en cada K1, también sin `nvgace`); causa sin confirmar, pedir `sudo sample <proceso> 3` en el próximo K1.
- NVGA 0.6.21 publica `nvga-copy-stats` en ioreg (llamadas, MiB y ms de page-on/page-off, y el máximo): K1 15:51, el hilo de WindowServer gastaba ~90 % en kernel a 12 flips/s con `nvga-copy-mode` = bar1 (lecturas de VRAM por BAR1: 9 MiB/s). Si `page-off-ms` o `page-on-ms` dominan, probar `nvgace=1` (copy engine, ~6 GB/s; cae a BAR1 si el canal falla).
- NVGA 0.6.20 → build actual; NVGFB 0.1.7 → 0.1.10 (tamaño de la cabeza publicado sin el work loop); NVGMetal con hazard tracker (0c3e1a4) y paginador de VRAM cableado (#185: registro de uso por textura + migración asíncrona, sin validar en GPU).
- Sigue **apagado por defecto**: puerta de VRAM, ASPM, RTD3, HDR, `nvgpatwc`.
- Cada uno de B1–B10 está ligado a su fila de PENDIENTES.md; tras el K1 se actualiza ese documento con PASS/FAIL por fila.

## Lo que este K1 NO prueba (sigue pendiente)

OpenGL/Zink (GL1b/GL2), vídeo/VideoToolbox y NVGVideo en la RTX, audio HDMI real, RT, Metal 4, DLSS/CUDA, multi-GPU, rotación/DSR/surround, emitir HDR. Cada uno necesita su propio paquete de arranque; ver PENDIENTES.md secciones 9–13.
