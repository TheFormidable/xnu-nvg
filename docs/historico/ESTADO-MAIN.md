# Estado de `main` (actualizado 2026-12-05, 07:45 UTC)

Isaac pidió (2026-12-04 22:03 UTC) traer a `main` todo lo que funciona de forma estable. Este documento dice qué
entró, en qué commit de cada rama, con qué validación, cómo se activa y qué quedó fuera.

**Criterio de «estable»:** validado en la RTX 5050 (arranque normal, o K1 del 12.º arranque con PASS y 0 Xid) y con
las pruebas de host en verde. El código del kernel entra en la versión exacta que arrancó en la tarjeta; las
herramientas y los documentos, en la versión que se ejecutó. Lo que aún falla no entra. El inventario de partida es la
sección 7 del tercer informe consolidado (grupos A–H).

**Nombres cortos** (solo en la documentación; el código y los bundles no cambian de nombre): **NVG-RMP** = NVGRM (RM
oficial como kext), **NVG-DSP** = NVGDisplay (NVKMS), **NVG-FBR** = NVGFramebuffer, **NVG-ACC** = NVGAccelerator
(y NVGAControl), **NVG-MTL** = NVGMetal, **NVG-AIR** = compilador AIR → NVVM → S3.

## Tercera integración (2026-12-05 07:45 UTC, PR `claude/main-auto-4`): F4, WindowServer compone con NVG-MTL

Isaac (07:38 UTC): detener todo, subir lo funcional y documentar el plan. El plan con todo lo pendiente está en
[PLAN-ESCRITORIO.md](PLAN-ESCRITORIO.md). Entra la pila exacta que arrancó del 19.º al 23.º K1:

| alias | rama @ commit | validación en la tarjeta |
|---|---|---|
| NVG-RMP | `claude/nvgrm-k1-20` 023831c (nvgrm-k1-14 18bb9cb, con D-K40 y ukc, + #100 `nvgRmNewClient`/XnuNvgRMT) | 18.º–23.º K1, kext `k1uvm-acc` (UUID EE8A2CED) |
| NVG-ACC | NVGA 0.6.0 cc9290f : NVGARMTClient (puerta RM para procesos con sandbox) | 19.º flip 240/240 (0.5.11); 21.º NotificationCenter con dispositivo; 23.º WS compone sobre 0.6.0 |
| NVG-MTL | `claude/nvgmetal-m3` 24aae5b («f4k», runtime rt-113 5e0adc5): SPI de MTLDevice, newBufferWithIOSurface, newTextureWithBytesNoCopy, prioridades de cola, carga en el WindowServer de plataforma, NSError a nil, ws-req (#139) | 23.º K1: WindowServer compone el escritorio sin caídas |
| NVG-FBR, NVG-DSP | ya en `main` (#150: 9a49147; display-out16 9fbc31f) | 19.º: 271/271 flips a 84,9 Hz, 0 Xid |

Falta la imagen en el monitor: ver el plan. Queda fuera lo que aún no arrancó (NVGA 0.6.1–0.6.4, m3 después de
24aae5b, #156).

## Segunda integración (2026-12-05, PR `claude/main-auto-2`)

Isaac (05:22 UTC): seguir llevando a `main` lo validado y actualizar la documentación. Entra lo validado en la tarjeta
en el 14.º y 15.º arranque K1:

| alias | contenido | rama @ commit | validación en la tarjeta | cómo se activa |
|---|---|---|---|---|
| NVG-MTL + NVG-AIR | NVGMetal M3 (F1) y lo fusionado encima (#72–#143): modelo de ejecución, colas y command buffers, sincronización, texturas, render, ICB, composición de Core Animation, presentación de WindowServer (D1–D8), caché de pipelines, arreglos de air2nvvm y S3 | `claude/nvgmetal-m3` @ 7269cb9 (PR #43, entra por `claude/main-auto-3`) | 15.º K1: sync 37/37, cómputo 20/20, texturas 82/82 + WS 190/190, render 231/231, ICB 39/39, composición 1733/1738 | NVGMetal se instala aparte con vuelta atrás (`metal/`); no toca el sistema por sí mismo |
| NVG-RMP (vfd) | bind de imagen dentro de un bloque de memoria compartido (NVOS46 con desplazamiento físico) | #125, dentro de `claude/nvgmetal-m3` | 15.º K1 con NVGMetal | runtime de usuario |
| NVG-ACC | NVGAccelerator 0.5.7: A3m, A4 (superficies, holds), A8 en sala limpia, P5/P9, copy engine para page-off (D-A12) | 1bc1664 | `nvga_ctl all`, etapa `ce` PASS en el 14.º y 15.º K1 | auxKC; inerte salvo `nvga=1` y `nvgaccel=1` |
| NVG-FBR | apagar el head en reposo de pantalla (doze) y encenderlo al despertar | `claude/nvgfb-dpms` 14a93cd (PR #51) | reposo/despertar en la tarjeta | auxKC + `nvgfb=N` |
| NVG-AIR | cobertura de los shaders de WindowServer y `--fc` por nombre | `claude/air2nvvm-cobertura` (PR #49, fusionado 00:20 UTC) | solo pruebas de host (122/0) | herramienta de compilación |

**Corrección (06:30 UTC).** La fusión de #144 (591dd5f) llevó una copia vieja de `claude/nvgmetal-m3` (66967b4, la
sonda F1) porque el clon de integración solo traía `main` y la referencia local de m3 estaba desactualizada. El
contenido real de m3 (#72–#149, más #128 del plan de WindowServer en CPU) entra con `claude/main-auto-3`. Lo de m3
posterior al 15.º K1 (#145–#149: usage Unknown, lock de composite, presented handlers, `--heap-index raw`, sonda nil)
tiene pruebas de host y CI en verde, pero aún no se ha validado en la tarjeta.

Queda fuera hasta el 16.º K1: NVGA 0.5.10, NVGFB #142 (testigo del flip y `nvgfb_cancel`), F4 (relogin de
WindowServer sobre NVGA) y NVGRM D-K40 (#30).

## Primera integración (2026-12-04, PR #41): lo que entró

| grupo | contenido | rama @ commit (PR) | validación en la tarjeta | cómo se activa |
|---|---|---|---|---|
| A | Stage 145: backend propietario para Metal, zero-copy de IOSurface en VRAM, sparse (#19, #21, #22), compilador AIR → NVVM → S3 en proceso (#32), K0b–K0f del RM propio (#15–#18), CI de host (#6) | `stage145-metal-proprietary` @ 50d2876 | arranque normal: MetalTest Stage 145; pb39k2 4/4 (AIR → `VkPipeline` en proceso) en normal y K1 | lo usa el plugin de la referencia cuando se le indica; no cambia nada del sistema por sí mismo |
| B | prefijo `nvg_` de `nvg_sparse` (#23); `--sparse` en `s145/metaltest-run.sh` (#24); rechazos del heap con su motivo (#25); rondas S3 en NVGRM y caché de claves tras reinicio (#38) | `claude/nvg-core-sparse-prefix` @ 74ae842 (#23), `claude/vfd-heap-refusal-reason` @ 643201d (#24, #25), `claude/air2nvvm` @ f2a490a (#38) | sparse4-extra: 4 PASS, 0 FAIL, 4 UNSUPPORTED, guarda limpia; pb27k (caché tras reinicio y cambio de kernel) | sparse solo con `--sparse` |
| C | NVGRM K1: RM oficial 620.70.06 como kext, escalera física, arreglo del contador de eventos de xnvg-v1 (4be7345, e503ac1), sondas k1perf y k1alloc, memoria de sistema mapeada a la tarea por su propio búfer (D-K39, aa5d208) | `claude/nvgrm-k1` @ 9761a2c (#30) | 12.º K1: `K1 RUN PASS up to R8`, 0 Xid, GPU lista en 9,7 s; 13.º K1 con D-K39: escalera y k1sus7 (mapeo rápido) PASS, k1alloc ejecutado; latencia p90 10,17 → 0,037 ms (lat12b), 3D 9/9 a 0,107–0,144 ms por submit | inerte salvo `xnvg=1` y `-nvoff`; solo desde la memoria USB (`kernel/k1/k1_usb.sh`) |
| C | guarda pb de K1 (cuenta los Xid de XnuNvgRM sin el NVRM de la referencia) | `claude/air2nvvm-k1` @ bdac47d | pb39k2 en K1 | runners `research/nvvm_graphics/pb/` |
| C | NVGDisplay D0–D2: NVKMS oficial 620.70.06 sin modificar + capa XNU | `claude/nvgdisplay-d1` @ 2b0e2ed (#27) | 12.º K1: 7 conectores (1 HDMI + 3 DP++, igual que el DCB), EDID 256 B, 1920×1080, 0 Xid | kext aparte, solo en K1 |
| C | NVGFramebuffer F0–F3 (IOFramebuffer sobre la KAPI oficial), arranque en el modo preferido del EDID | `claude/nvgfb-f3` @ 4963300 (#26, #29) | 11.º K1 primera imagen; 12.º EDID (MSI MP242L), 60/99,65 Hz y 720p, hotplug visto por Isaac; 13.º 26 modos con el preferido primero | auxKC + `nvgfb=N`; inerte sin el boot-arg |
| C | NVGAccelerator A0–A3a: diseño, capa de IOAcceleratorFamily2 generada, backend RM y NVGAControl | `claude/nvga-a3` @ d26b2c0 (#28, #31, #33) | 11.º y 12.º K1: `nvga_ctl selftest` 40 y 200 MiB, 0 fallos, sin fugas | NVGAControl desde la memoria K1 con `nvga=1`; selftest con `sudo` |
| D | nvidia-uvm oficial 620.70.06 dentro de NVGRM sobre ukc (U0–U6), registro del kernel en ioreg (`xnvg-log`) y parámetros `nvidia_uvm.*` por boot-args | `claude/nvgrm-uvm-u4` @ dc68379 (#35, #36, #37), a través de `claude/nvgrm-k1-13` @ e1f1e0c | 12.º K1: U1–U5 ret 0, `REGISTER_GPU` de la 5050 en 150 ms; 13.º K1 (kext k1uvm-map = e1f1e0c): escalera L1–R8 y U6 PASS, 0 Xid | kext K1 construido con `kernel/k1/build_kext.sh … --uvm` |
| E | CUDA, ray tracing y NGX sobre NVGRM (stages 146–149): libcuda opcional, NVML propia, sin `SANDBOX_RUNTIME` en NVGRM, `VK_KHR_ray_tracing_pipeline`; fuga del actualizador de NGX cerrada (#39); la misma corrección del contador de eventos | `claude/k1-fence-latency-fix` @ 281f34e (`stage149-nvgrm` b48f06c + #39 + ronda de latencia) y `claude/ngx-updater-spawn` @ 5ba16c7 (#39) | 12.º K1: PTX 1024/1024, ray query, RT pipeline, NGX y DLSS SR/DLAA/RR/FG/MFG PASS, k1all2 rc 0, k1leak1 fds 32/32/32, 0 Xid | libcuda solo se carga bajo demanda; `NVG_SANDBOX_RUNTIME_DEFAULT` devuelve el sandbox |

Arreglos hechos al integrar (commit f427518 y las fusiones):
- **CI de host en Linux.** Fallaba desde `stage148-uvm-hw`: el runtime (que solo corre en macOS) usaba funciones de
  Darwin sin su alternativa para la compilación de pruebas en Linux. Cada una tiene ahora su rama `#else` de glibc; el
  código de macOS no cambia. `test_guest_seqpacket` (CommonCrypto, nombres abstractos como ficheros del tmp de Darwin)
  corre solo en Darwin. El paso de NVGFB clona las cabeceras KAPI en una carpeta propia.
- **`docs/historico/diseno/K-UVM-nvgrm.md`.** Las dos mitades (U0–U2 de la rama UVM y CUDA sobre NVGRM de `stage149-nvgrm`)
  usaban los mismos números de sección; las de CUDA pasan a §10–§13 y las referencias que apuntaban a ellas se
  actualizaron.
- `native/rmt_xnvg.c` queda en la versión de `claude/nvgrm-k1` (e503ac1: 1024 conexiones y aviso único si la tabla
  se llena), que es la más reciente de las tres copias del arreglo.

## Lo que quedó fuera y por qué

| qué | rama / PR | motivo | cuándo podría entrar |
|---|---|---|---|
| Contexto CUDA en NVGRM: gettid real, PERF_BOOST reenviado (`NVG_CUDA_PERF_BOOST`), clase 0x40, VIDMEM de 2 MiB, TSG sin VA, MAP_FIXED en `GET_ADDR_SPACE_TYPE` | `claude/k1-cuda-ctx` (c492c18, ed0e1f2) | `cuDevicePrimaryCtxRetain` sigue en 304; grupo G del inventario | cuando el contexto primario pase en K1 con la regresión completa |
| Sonda NGX con carga continua y reutilización (k1sus2/3) | `claude/k1-ngx-sustain`, `claude/k1-ngx-reuse` | están apiladas sobre `claude/k1-cuda-ctx` (incluyen sus cambios del runtime) | junto con el contexto CUDA, o reaplicadas sobre `main` |
| NVGAccelerator A3m (familia IOAccelerator mínima para Metal) | `claude/nvga-a3m`, PR #40 | sin probar en la tarjeta; out2 no enlazaba (`_thread_call_cancel_wait`), corregido en fecca83 y pendiente de recompilar | tras el 13.º K1 |
| NVGA A4 (entradas de semaphore surface) y `nvga_vkcopy` | `claude/nvga-a4`, PR #34 (borrador) | A4 no probado en la tarjeta; el inventario lo deja fuera | con A3m |
| Puente MetalFX → NGX | `claude/mfx-ngx-bridge` | solo pruebas de host, apagado hasta la ronda en la tarjeta | tras su ronda física |
| Precisión de Metal (`metal_math`) | `claude/ulp-precision`, PR #20 (borrador) | falta u9 (FPS en ventana exclusiva); la fusión con el air2nvvm actual conflictúa en `air2nvvm.cpp` y hay que resolverla en su hilo | después de u9, con el modo Metal por defecto y el aproximado apagado (decisión de Isaac, 04:57 UTC) |
| Sonda de latencia Stage 144g (`--event-latency`) | `gfx-event-latency`, `claude/k1-event-count-lat` | su traza de polls (`evtrace.c`) choca con `NVG_EVENT_TRACE` de `stage149-nvgrm`, que ya cubre lo mismo; unirlas es trabajo nuevo | si se quiere mantener la sonda, reaplicarla sobre `main` |
| Plugin de the reference driver (#39, #40) | otro repositorio | grupo H: van a la referencia, no aquí | — |

Posterior a lo que ya está en `main`, todavía sin arrancar en la tarjeta: NVGRM D-K40 (57e9deb, puesta a cero y
búsqueda física de la memoria de sistema) y NVGFB 2aa4c14 (una entrada por tamaño y refresco).

## Fusión automática de PRs

Isaac (2026-12-04 23:08 UTC): fusionar sin preguntar los PRs que funcionan. Criterio: validado en la tarjeta, o con
pruebas que no necesitan la tarjeta y pasan; sin conflictos. Una CI roja por algo ajeno al PR no lo bloquea, pero se
anota. Lo que no cumple queda abierto con su motivo. Un PR cuyo contenido ya está en `main` se fusiona en su propia base
para cerrarlo; lo validado que aún no está en `main` entra por un PR de integración como este.

## Documentos de estado

| documento | qué cuenta |
|---|---|
| `docs/historico/diseno/K1-primer-arranque.md` | arranques K1 1.º–12.º, escalera, switches (§19: 12.º arranque, UVM y CUDA) |
| `docs/historico/diseno/K-UVM-nvgrm.md` | UVM en NVGRM (U0–U2, U4–U6 y el registro del kernel en §10) y CUDA sobre NVGRM (§11–§14) |
| `docs/CUDA-UVM.md` | puente CUDA/UVM del runtime |
| `s148/fence-latency.md` | latencia submit → fence y su arreglo (§4) |
| `s148/ngx/known-issues.md`, `s148/ngx/juegos-medicion.md`, `s148/ngx/launch-ngx-updater.md` | NGX: problemas conocidos, protocolo de medida en juegos, fuga del actualizador |
| `kernel/accel/README.md`, `kernel/accel/docs/NVGA-*.md` | NVGAccelerator A0–A3a |
| `docs/historico/diseno/D0-D1-nvgdisplay.md` | NVGDisplay D0–D2 |
| `docs/historico/diseno/NVGFB-00-diseno.md` | NVGFramebuffer (§10: resultado físico) |
| `docs/historico/diseno/00-INDICE.md` | NVGMetal, diseño de independencia de la referencia |
| `docs/STAGE-144.md` | 3D por el ICD propietario |

Los PR abiertos que este documento cubre siguen abiertos en GitHub; su contenido ya está en `main` hasta el commit
indicado, y lo que tengan después entra con la condición de la tabla de arriba.
