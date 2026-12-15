# xnu-nvg

Pila de controladores NVIDIA **propios de XNU** para macOS Intel (x86_64, OpenCore) sobre una RTX 5050 (Blackwell, GB207).
Corre el driver **propietario NVIDIA 620.70.06** sin modificarlo (RM, NVKMS, UVM, ICD Vulkan y compilador) y le pone encima
solo **adaptadores** a XNU: nuestro código no reimplementa lo que NVIDIA ya ofrece ([docs/ADAPTADORES.md](docs/ADAPTADORES.md)).
Sin Mesa NVK/NAK y sin la referencia en producción. Objetivo: escritorio acelerado y juegos Metal con el driver propietario.

Rama de trabajo: **`claude/nvga-24H241`** (macOS Sequoia 15.8.3, build 24H241). Hardware de referencia: Ryzen 5 5500, RTX 5050, monitor MSI MP242L.

## 1. Estado (15-dic-2026)

**K1 de hoy (15-dic, 00:55 hora de Bogotá; `build/siguiente`, instalado con `tools/tanda_final.sh`; datos en `k1-results/tanda-20261215-005607` y `k1-results/diario-20261215-005607`):**
- **56 PASS, 16 FAIL, 8 SKIP y 0 Xid** en las 80 comprobaciones automáticas (`checks.txt`, una línea por función y fila de la auditoría). WindowServer estable todo el arranque (en reposo 3 % de CPU, memoria plana).
- Validado a ojo por Isaac: **rotación** (90/180/0) y **vídeo de Angry Birds** sin negro (barrera entre texturas de un mismo plano IOSurface, e9c2899).
- **OpenGL de NVIDIA en todo el sistema**: NVGGL publicado en `IOGLBundleName`, todas las apps salvo procesos del sistema usan el GL propietario; Firefox GPU Helper lo carga (VSBM 52,3 FPS, récord).
- Leído en la tarjeta por primera vez: BAR1 automático (8 GiB en 0x7c00000000 con write-combining), PCIe x8 8 GT/s, capacidad HDR del monitor, DPMS, captura de pantalla, desalojo con `NVG_PAGEABLE=1`.
- NVG-MTL: MetalTest 44/1 (solo `mesh_shader`, que necesita `NVG_MESH=1`), ICB 6/6, args 25/25, compute 44/44, Lanczos, BC3, YUV 4:2:2 sobre IOSurface, MetalFX espacial; vídeo VT con decodificador NVG: 59/59 cuadros idénticos y BGRA igual que el software. Shaders de WindowServer en GPU: 207/220 sin fallos y 13 sin pipeline, 0 Xid.
- **FAIL abiertos** (detalle y fila en [docs/AUDITORIA-REFERENCIA.md](docs/AUDITORIA-REFERENCIA.md), "K1 15-dic"): gamma (Night Shift sin commits), cola de VRAM/borrado por CE, utilización en PerformanceStatistics, AIR `raster_order_group` (S6), `amplification_id` (M10), `audit.metal` 3/10 por interpolación sin vertex (S10), RT 15/16 (M36), mesh-object (M11), texturas/caps (Memoryless y MSAA 2x), **caídas del Ajedrez** con el GL de NVIDIA (18 informes) y CUDA sin contexto primario (801). ASPM L1 falla por hardware (el puerto no lo admite).
- Paridad recalculada: % validado en GPU RMP 65, FBR 53, ACC 68, MTL 83 ([docs/PARIDAD-PORCENTAJE.md](docs/PARIDAD-PORCENTAJE.md)).

**Anterior (14-dic):**

**Validado en la tarjeta (K1 diario, 13-dic 21:35 hora de Bogotá; `k1-results/diario-20261213-213538`):**
- Escritorio acelerado: WindowServer compone con NVG-MTL y no cae en todo el arranque; flips por NVG-ACC → NVG-FBR; cursor por hardware.
- MetalTest 41/0 (micro 12/0, escena PASS). Launchpad ×3 y Centro de Control ×3 sin Xid; en uso normal, 0 Xid.
- Cambio de tasa de refresco 85→60→85 sin negro; rotación 90/0 (la compone WindowServer); **sueño y despertar por defecto** (`xnvgpm=0` lo apaga).
- **BAR1 automático**: sin `xnvgbar1`, NVG-RMP lo coloca por `_CRS` en 0x7c00000000 (8 GiB). PAT write-combining por defecto (subida 6,3 GB/s).
- **OpenGL de NVIDIA** en apps (#270): Ajedrez servido por el GL propietario (916/975 entradas, ~1,6 ms por cuadro).
- Fetch `[[color(n)]]` sin copias (`NVG_FETCH_LOCAL=1`) y paginación del driver (`NVG_PAGEABLE=1`): mismos resultados que la ruta por defecto; siguen opt-in hasta una medida de rendimiento.

**Validado en la tarjeta el 14-dic (tanda 0638: NVGA 0.6.38, NVGFB 0.1.11, NVGMetal da5cbb7b; `k1-results/ab-20261214-k1-14l`):**
- **Angry Birds Reloaded (Metal, Unity) jugable a pantalla completa**: se ve (antes negro), vídeo de Apple Arcade sin parpadeo, estrellas al ganar; 45/45 pipelines, 0 rechazos, 0 Xid, 0 command buffers fallidos en WindowServer. Confirmado a ojo por Isaac.
- Causas arregladas (todas generales, no por app): opcode S3 `0xc0a` (FSET con registro uniforme) que dejaba en placeholder el pipeline de composición de WindowServer; tabla de planos de NVGA dinámica (0.6.37, crece al doble, sin tope fijo como la referencia); `setBytes` de 0 bytes legal; textura en otro formato sobre un plano de IOSurface con los mismos bytes por fila (vídeo de Unity); `exp2/log2` en vertex como MUFU (estrellas); NVGA 0.6.38 vuelve a subir a VRAM una IOSurface escrita por CPU sin page-off (seed movido: el vídeo mostraba cuadros de hace 6 del pool; también el primer segundo gris de QuickTime); un plano de scan-out recién dado espera su primera escritura (0.6.36).
- Vídeo por el decodificador NVG dentro del proceso (Angry Birds: H.264/HEVC por NVGVideo); QuickTime sube las superficies sin huecos.

**K1 14-dic noche (tanda 0648/0650: NVGA 0.6.39 f01a81c6, NVGFB 0.1.11 8867c2ce, NVGRM 097398ee, NVGMetal 0650 fa7fb73b; `k1-results/k1-0646-1502`, `k1-0648-1643`):**
- MetalTest 41/0/7, sondas de capacidades 42/1/5 (solo `mesh_shader`), escena 163,66 FPS, 0 caídas. Desde ec4d5f4c/f6cdf5f6 se anuncian Common1-3, Mac2, BC y MSAA 4x.
- **Vista Previa**: dibuja (antes gris). Los kernels Lanczos de CoreImage traen la sección NVuc 60 (threadgroup estático grande); el oráculo pb52 dice que el driver lleva el tamaño solo en el estado +0x44 (7ea4ad66). Reflexión y stitcher de CoreImage: 90fdf146, 499a9635, 67b9acf.
- **QuickTime**: vídeo bien desde el primer cuadro (DPB que vaciaba FinishDelayedFrames, 561ab64; pool propio en el formato del cliente, 38425b1/8390640) y la barra de progreso ya no retrocede (señales P3 en orden, abbf357/19427af; generación P3, ed042b9). Confirmado por Isaac.
- **Pantalla de carga de Apple**: ya no retrocede (misma causa que la barra). La copia de la imagen GOP de bf2eb13a tumbaba el arranque (dirección física mapeada como virtual); arreglada en 8fc59f34 y apagada por defecto (`nvgbootshot=1` la enciende, sin validar).
- **Rotación**: NVGFB publica los bits del escalador (IOFBTransform 0x30) y CoreDisplay genera y aplica timings girados (4d8b7c75); volver a 0 al primer intento (2be98b41).
- **Ajedrez** (GL de NVIDIA), **Launchpad** y **WebGL en Firefox** (vsbm, d0d39ae: sample positions y depth-stencil state) funcionan. Blit BC en niveles menores que un bloque (09da40f).
- **Abiertos**: parpadeo del vídeo de Apple Arcade al entrar a Angry Birds (volvió con la 0648) y WebGL en Brave (vsbm). En la 0650 van el arreglo de constantes por etapa de air2nvvm (`--fc` que una etapa no declara) y las texturas sobre buffer de WindowServer por la ruta de copia (8f3cd55). Detalle de WebGL en [docs/WEBGL.md](docs/WEBGL.md). **Safari descartado**: su sandbox no deja mapear código de /Library/GPUBundles. Plan: [docs/TANDA-FUNCIONAL.md](docs/TANDA-FUNCIONAL.md); causas visuales: [docs/AUDITORIA-VISUAL.md](docs/AUDITORIA-VISUAL.md).

**Límites conocidos:** el driver exige filas de 128 B en imágenes lineales también con el pitch explícito, e IOSurface da 64 B, así que parte de las superficies de WindowServer va por la copia P3. El Xid 109 de la prueba ws_gpu (`fbs_slice_trilinear` de CoreImage) era de la prueba: leía rangos de bucle de una textura Private sin inicializar; ws_gpu ya rellena todas las texturas (no es del driver ni del escritorio). PCIe a x8 8 GT/s y sin ASPM L1 en el puerto.
**Nada se da por operativo sin validación física**; lo experimental va detrás de un selector. Detalle: [docs/PENDIENTES.md](docs/PENDIENTES.md) y [docs/PARIDAD-REFERENCIA.md](docs/PARIDAD-REFERENCIA.md).

## 2. Cómo funciona

Nombres cortos (solo al hablar; el código y los bundles conservan los largos):

| alias | componente | qué es | dónde |
|---|---|---|---|
| **NVG-RMP** | `XnuNvgRM.kext` (NVGRM + NVGUVM) | El RM y `nvidia-uvm` oficiales 620.70.06 compilados **sin cambios** como Mach-O de kernel + la capa XNU (`nvxnu_*`, `ukc`: nuestra capa Linux mínima, Apache-2.0). Publica el servicio `XnuNvgRM` y el user client `XnuNvgRMT` (transporte `xnvg-v1`). Carga el firmware GSP, redimensiona BAR1 y lee PAT/PCIe | `kernel/xnu`, `kernel/k0c`, `kernel/k1`, `kernel/uvm` |
| **NVG-DSP** | `NVGDisplay.kext` | NVKMS oficial 620.70.06 sin modificar sobre XNU (modos, EDID, flips por la KAPI) | `kernel/display` |
| **NVG-FBR** | `NVGFramebuffer.kext` | `IOFramebuffer` de macOS sobre la KAPI de NVKMS: modos por EDID, vblank, flips, cursor HW, gamma | `kernel/nvgfb` |
| **NVG-ACC** | `NVGAccelerator.kext` (NVGA) y `NVGAControl.kext` | `IOAccelerator` en sala limpia sobre `IOAcceleratorFamily2`: lo que WindowServer, IOSurface y Metal abren. Superficies en VRAM, copy engine, cola de flips hacia NVG-FBR. `nvga_ctl` es su herramienta de diagnóstico | `kernel/accel` |
| **NVG-MTL** | `NVGMetal.bundle` (en `/Library/GPUBundles`) | Plugin Metal: frontal Objective-C + `nvg-core` (C): colas, command buffers, texturas, sincronización, render, presentación de IOSurface | `metal/` |
| **NVG-AIR** | `air2nvvm` | Única ruta de shaders: **AIR → NVVM → compilador de NVIDIA → S3** (`VK_KHR_pipeline_binary`), en el mismo proceso | `research/nvvm_graphics` |
| runtime | `libnvg_abi`, `libnvg_vulkan` | Carga las bibliotecas ELF/Linux del driver propietario (ICD Vulkan, compilador) dentro de procesos macOS y traduce su ABI y sus ioctl del RM a `XnuNvgRMT` | `native/` |
| extras | NVGGL (OpenGL por Zink), NVGVideo (Vulkan Video), audio HDMI/DP, selección de GPU, RT, puente MetalFX→NGX | `gl/`, `metal/video`, `kernel/audio`, `kernel/gpusel`, `metal/core` | ver [docs/PENDIENTES.md](docs/PENDIENTES.md) |

Camino de un fotograma:

```
App Metal ─► NVG-MTL ─► NVG-AIR (AIR→NVVM→S3) ─► ICD Vulkan propietario (ELF, en proceso)
                │                                        │ ioctl del RM (libnvg_abi)
                │ IOSurface                              ▼
WindowServer ─► NVG-ACC ───────────────────────────► NVG-RMP (RM 620.70.06 + UVM) ─► GPU (GSP)
                │ flip
                ▼
          NVG-FBR ─► NVG-DSP (NVKMS 620.70.06) ─► monitor
```

- **NVG-RMP** es el único que toca la tarjeta. NVG-DSP, NVG-ACC y el runtime de usuario piden todo al RM por sus tablas de operaciones y por `XnuNvgRMT`.
- **NVG-FBR y NVG-ACC deben ir en el auxKC** (dependen de `IOGraphicsFamily` e `IOAcceleratorFamily2`, que viven en el System KC; OpenCore no puede inyectarlos). NVG-RMP y NVG-DSP entran por OpenCore desde el USB.
- **Puerta de seguridad**: todo es inerte salvo con `xnvg=1` en un arranque K1. El arranque normal del disco no se toca.

## 3. Cómo se construye (en el Mac, solo CPU)

Requisitos: macOS Intel con SDK 26+ (Command Line Tools), MacPorts (LLVM 20, xz, zstd, Python 3.9+). Detalle: [docs/BUILD-INDEPENDIENTE.md](docs/BUILD-INDEPENDIENTE.md).
Los kexts y el código Objective-C **no se compilan en la nube**.

Primera vez (descarga y verifica OGKM 620.70.06, Vulkan-Headers 1.4.370 y las bibliotecas NVIDIA; compila runtime, air2nvvm y todos los kexts; no instala ni carga nada):

```bash
git clone --branch claude/nvga-24H241 https://github.com/TheFormidable/xnu-nvg.git ~/xnu-nvg && cd ~/xnu-nvg && bash tools/build-independent.sh all --install-tools
```

Recompilar un componente (tras `git pull --no-edit origin claude/nvga-24H241`; los nombres de salida bajo `build/` son libres):

```bash
cd ~/xnu-nvg \
&& bash kernel/k1/build_kext.sh vendor-local/ogkm620 build/nvgrm --uvm \
&& bash kernel/display/build_kext.sh vendor-local/ogkm620 build/nvgrm build/nvgdisplay \
&& bash kernel/nvgfb/build_kext.sh target vendor-local/ogkm620 build/nvgfb \
&& bash kernel/accel/kext/build_kext.sh vendor-local/ogkm620 build/nvga \
&& bash kernel/accel/control/build_kext.sh vendor-local/ogkm620 build/nvgacontrol \
&& bash metal/frontal/build_macos.sh build/nvgmetal && bash metal/install/make_bundle.sh build/nvgmetal build
```

Salidas: `build/nvgrm/XnuNvgRM.kext`, `build/nvgdisplay/…`, `build/nvgfb/target/NVGFramebuffer.kext`, `build/nvga/…`, `build/nvgmetal/install/NVGMetal.bundle`. Cada script termina con `… BUILD PASS` o `STOP:`.

## 4. Cómo se instala y se arranca (K1)

**K1** = arrancar desde un **USB OpenCore separado** (el disco interno y su EFI no se tocan; la recuperación es arrancar sin el USB). Guía completa con pruebas, recogida de datos y vuelta atrás: [docs/K1-PLAN.md](docs/K1-PLAN.md).

1. **Una vez**, firmware GSP (copia verificada por SHA-256 a `/Library/Application Support/xnu-nvg/firmware/620.70.06/`):
   `sudo ~/xnu-nvg/kernel/k1/install_firmware.sh ~/Downloads/NVIDIA-Linux-x86_64-620.70.06.run`
2. **Desde el disco normal**, instalar (cada script guarda copia y se puede deshacer):

```bash
sudo ~/xnu-nvg/kernel/accel/kext/install_auxkc.sh install ~/xnu-nvg/build/nvga \
&& sudo bash ~/xnu-nvg/kernel/nvgfb/mac/aux_nvgfb.sh install ~/xnu-nvg/build/nvgfb/target/NVGFramebuffer.kext \
&& sudo ~/xnu-nvg/metal/install/nvgmetal_install.sh install ~/xnu-nvg/build/nvgmetal/install/NVGMetal.bundle
```

3. **USB OpenCore**: poner NVG-RMP y NVG-DSP en su `Kernel → Add` y los boot-args del perfil K1 (hace copia del `config.plist`; el USB debe reescribir `boot-args` en cada arranque):
   la partición del USB se monta ahora como `/Volumes/EFI` (ya no `NVUVMEXP`), así que se pasa su punto de montaje como último argumento:
   `cd ~/xnu-nvg && D=$(diskutil list external physical | awk '/EFI/{print $NF; exit}') && sudo diskutil mount $D && V=$(diskutil info $D | sed -n 's/^ *Mount Point: *//p') && sudo kernel/k1/k1_usb.sh k1 build/nvgrm --display build/nvgdisplay --with "nvgace=1 nvgfbgamma=1" "$V" && kernel/k1/k1_usb.sh status "$V"`
   (el script comprueba que es un disco USB externo y no el de arranque).
4. Reiniciar **desde el menú Apple** (los apagados forzados dañan APFS) y arrancar con **F12 → USB**.

**Boot-args mínimos** (el perfil K1 los pone): `-v xnvg=1`. Habituales para diagnosticar: `keepsyms=1 debug=0x100 xnvgcrumb=1`. BAR1: sin `xnvgbar1`, NVG-RMP lo coloca por `_CRS` del puente (`bar1-auto`, en prueba en el K1 diario); `xnvgbar1=0x7c00000000` lo fuerza a mano (la vuelta atrás). Sueño/despertar va por defecto desde el 14-dic (`xnvgpm=0` lo apaga). Con `xnvg=1` ya se encienden NVGA, NVGAccelerator y NVGFB, y `nvgfbearly`, `nvgahold` y `nvgadesk` son el comportamiento por defecto.
Interruptores de emergencia (`=0` apaga): `nvga`, `nvgaccel`, `nvgfb`, `nvgfbearly`, `nvgahold`, `nvgadesk`. Interruptor de emergencia añadido el 12-dic: `nvgpatwc=0` (el PAT write-combining de BAR1 va por defecto). Opt-in (apagados): `nvgfbgamma`, `nvgace` (copy engine para page-off) y, en NVG-MTL, `NVG_PAGER`, `NVG_PAGEABLE`, `NVG_VRAM_GATE`. Por defecto desde el K1 del 12-dic (`=0` apaga): `NVG_TEXEL_BUFFER`, `NVG_DONE_SPIN_US` (100 µs de giro al completar command buffers) y `NVG_TESSELLATION` (en las apps; WindowServer y las cuentas de sistema siguen con el layout fijo).

Instalar todo lo que pide reiniciar de una vez: `sudo ~/xnu-nvg/tools/tanda_final.sh instalar build/siguiente` (deja `vuelta-atras.txt`; `sudo tools/tanda_final.sh vuelta-atras build/siguiente` lo deshace). Tras arrancar, todas las pruebas: `~/xnu-nvg/tools/tanda_final.sh pruebas` ([docs/TANDA-SIGUIENTE.md](docs/TANDA-SIGUIENTE.md)). Comprobación completa de un K1 en un solo comando: `~/xnu-nvg/tools/k1_diario.sh` (ver K1-PLAN, "K1 de uso diario"). Tras arrancar: `ioreg -rxw0 -c XnuNvgRM | grep xnvg-` (estado, `xnvg-pat`, `xnvg-pcie`) y, para recoger todo lo que dejó el arranque, `~/xnu-nvg/tools/k1_collect.sh 45`. Volver atrás: arrancar sin el USB, o `restore`/`remove` de cada instalador (en K1-PLAN).

## 5. Pruebas

- **CI de host** (`.github/workflows/host-tests.yml`, Linux, sin GPU): ABI y runtime, `nvg-core` de NVGMetal, NVGA (núcleo, RM, vtables), NVGFB contra las cabeceras KAPI, `ukc` con ASan/UBSan, UVM y conformidad de la capa XNU contra el RM real como Mach-O. En local: `bash kernel/accel/host/run_host.sh`, `bash kernel/nvgfb/host/run_host_tests.sh <ogkm> <out>`, `sh metal/core/test_core.sh`, `bash tools/build-independent.sh test`.
- **En la tarjeta** (solo K1): `tools/tanda_final.sh pruebas` (k1_diario + `tools/tanda/NN-*.sh`, una línea `CHECK PASS|FAIL|SKIP` por función en `k1-results/tanda-<fecha>/checks.txt`), `tools/k1_metaltest.sh` (MetalTest), `tools/k1_oracles.sh` (oráculos de layouts y teselación, atómicos), runners de `s145/`, `s148/`, `kernel/k1/`. Los resultados quedan en [k1-results/](k1-results).
- Cada resultado dice si es compilación, prueba de host o ejecución en hardware; las cifras de paridad son estimaciones, no validación.

## 6. Mapa del repositorio

| ruta | qué |
|---|---|
| `kernel/xnu`, `kernel/k0c`, `kernel/k1`, `kernel/uvm` | NVG-RMP: capa XNU, RM como Mach-O, kext K1 y su escalera física, `ukc` + UVM |
| `kernel/display`, `kernel/nvgfb`, `kernel/accel` | NVG-DSP, NVG-FBR, NVG-ACC |
| `kernel/audio`, `kernel/gpusel` | audio HDMI/DP y selección de GPU |
| `metal/` | NVG-MTL: `core/` (nvg-core), `frontal/` (Objective-C), `shader/`, `install/`, `video/`, `docs/` (diseño: empezar por `docs/00-INDICE.md`) |
| `research/nvvm_graphics/` | NVG-AIR (air2nvvm), GLVC, S3, sondas y oráculos `pb*` |
| `native/`, `include/` | runtime ELF/glibc (`libnvg_abi`), backend RM (`vfd.c`), transporte `rmt_xnvg.c`, contratos NGI/RMT |
| `gl/` | NVGGL: OpenGL por Zink sobre el ICD propietario |
| `s145/`, `s146/`, `s148/` | runners de MetalTest, CUDA/UVM/NGX y latencia de fences |
| `tools/` | build independiente, recogida y pruebas de K1, limpieza de ramas |
| `k1-results/` | datos de los arranques K1 |
| `docs/` | documentación vigente; `docs/historico/` = stages y planes superados (índice en [docs/INDICE.md](docs/INDICE.md)) |

## 7. Documentación

[docs/INDICE.md](docs/INDICE.md) clasifica toda la documentación. Lo esencial: [docs/K1-PLAN.md](docs/K1-PLAN.md) (instalar, arrancar, probar, volver atrás), [docs/AUDITORIA-REFERENCIA.md](docs/AUDITORIA-REFERENCIA.md) (lista única de lo que falta), [docs/PARIDAD-PORCENTAJE.md](docs/PARIDAD-PORCENTAJE.md) (% por kext), [docs/PENDIENTES.md](docs/PENDIENTES.md) (inventario anterior), [docs/PARIDAD-REFERENCIA.md](docs/PARIDAD-REFERENCIA.md) (comparación funcional con el driver de referencia), [docs/ADAPTADORES.md](docs/ADAPTADORES.md) (norma adaptar-no-reimplementar), [docs/RAMAS-INTEGRADAS.md](docs/RAMAS-INTEGRADAS.md) (qué se integró de cada rama).

## 8. Reglas del proyecto

- Nunca simular GPU, RM, fences ni extensiones; nunca quitar validaciones; nunca anunciar capacidades que no existen.
- No parchear bibliotecas de NVIDIA ni modificar WindowServer. NVKMS y el RM 620.70.06 van sin modificar; nuestra capa es solo XNU.
- Nada operativo sin validación física; lo experimental, tras un selector y apagado por defecto.
- No se distribuye ningún binario de NVIDIA. El paquete 620.70.06 se descarga y extrae en local (`prepare_driver.py`, SHA-256 fijado); el código abierto de NVIDIA (MIT) se clona en la etiqueta 620.70.06.
- Licencia preferida Apache-2.0; no se copia código GPL. El driver de referencia es solo guía de comportamiento, salvo lo escrito por nosotros.
