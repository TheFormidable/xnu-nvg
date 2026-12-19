# xnu-nvg

Pila de controladores NVIDIA **propios de XNU** para macOS x86_64 (OpenCore) sobre una RTX 5050 (Blackwell, GB207).
Corre el driver **propietario NVIDIA 620.70.06** sin modificarlo (RM, NVKMS, UVM, ICD Vulkan y compilador) y le pone encima
solo **adaptadores** a XNU: nuestro código no reimplementa lo que NVIDIA ya ofrece ([docs/ADAPTADORES.md](docs/ADAPTADORES.md)).
Sin Mesa NVK/NAK y sin la referencia en producción. Objetivo: escritorio acelerado y juegos Metal con el driver propietario.

Rama de trabajo: **`claude/nvga-24H241`** (macOS Sequoia 15.8.3, build 24H241). Hardware de referencia: Ryzen 5 5500, RTX 5050, monitor MSI MP242L.

## 1. Estado (19-dic-2026)

Cambios por fecha: [CHANGELOG.md](CHANGELOG.md).

**Arranque actual: `reinicio11-usb`** (instalado el 18-dic por la noche; comando, contenido y vuelta atrás en `k1-results/reinicio11-prep/LEEME.md`). Revisión tras el arranque, sin GPU (`k1-results/reinicio11-post-20261218-214219`): 4 kexts, XnuNvgUVMFault=1, frontal final41 0efa3e6d, 0 Xid, 0 pánicos; en reposo NVGMetal devuelve la memoria aparcada (6 de 6 «given back») y la VRAM baja a 1202/7759 MiB (antes 3082). La tanda y CUDA/Qwen siguen en curso.
- XnuNvgRM con UVM y fallos de página de CPU para la memoria gestionada (`XnuNvgUVMFault`), NVGA 0.6.51, NVGFB 0.1.12 y NVGDisplay 620.70.06.
- Entrega de usuario final41, firmada con B2: compute 63/63, reflect 25/25, tanda 55/0/3. NGX/DLSS da 16 de 16 sondas `NVSDK_NGX_VULKAN_Init` correctas con el NVML propio, que es el de por defecto (`NVG_NVML=nvidia` usa el de NVIDIA).
- Lo nuevo de este arranque:
  - **VRAM**: la memoria aparcada se suelta en reposo y el presupuesto ya no lleva un margen propio (b2d601a).
  - **No Man's Sky**: el SIGILL al arrancar se arregla abriendo el frontal en un hilo con 16 MiB de pila (4925600).
  - **DLSS**: SR y DLAA en el puente MetalFX→DLSS (8a45cfa).
  - **Vulkan para apps**: los cuadros van a un CALayer hijo (c91cc49).
  - **CUDA**: memoria gestionada (f36ffbc) y llama.cpp.

**Arranque anterior (reinicio10-usb, 18-dic, `k1-results/reinicio10-post-20261218-142850`):** tanda 74 PASS, 0 FAIL, 13 SKIP, compute 63/63 y reflect 25/25. Sin Xid ni pánicos. Vulkan para apps instalado.

**Hecho el 18-dic** (detalle en el CHANGELOG):
- **CUDA de punta a punta** en la GPU: contexto, memoria (también la gestionada), cubin sm_120 y kernels, IPC entre procesos, interop con Vulkan, cudart, NVRTC, cuBLAS y OptiX (trace y denoiser).
  - Los programas nativos de macOS usan `libcuda.dylib` y sus hermanas.
  - llama.cpp compila con clang `-x cuda` y carga en la GPU (`tools/cuda-llama.sh`). Quedan fallos en algunos kernels cuantizados.
- **Cambio de tasa de refresco** (NVGFB 0.1.12), validado por Isaac.
- **Vulkan propietario para apps de terceros** (`tools/vulkan-apps.sh`): vkcube por el loader de Khronos y Minecraft 26.4.1 con su MoltenVK redirigido (145 FPS vistos en pantalla).
- **No Man's Sky entra al mundo**, aunque queda una rejilla sobre la imagen. WebGL de Firefox va con el GL de NVIDIA y el de Brave con NVIDIA por ANGLE Metal.
- B2 (AMFI encendido) desde reinicio3-usb. Boot-args mínimos: `-nvkmsnosmooth ipc_control_port_options=0 -v keepsyms=1 debug=0x100 xnvg=1 xnvgcrumb=1`.

**Arreglado y validado el 17-dic:**
- **Angry Birds**: el parpadeo del vídeo de Apple Arcade está resuelto (Isaac, reinicio3-usb/final14). Volver con Cmd+Tab ya no choca con el tope fijo de 256 binds sparse: ahora es una tabla dinámica (cc27494), validada con 600 texturas sin rechazos (`k1-results/abi-sparse-ios-20261217-160159`).
- **SIGILL de WindowServer** (17-dic 17:39): era un desbordamiento de pila al liberar muchas texturas a la vez en `mtl_dealloc`. Las liberaciones diferidas ya no se anidan (968f598).
- **Filas de 128 B**: NVGA 0.6.43–0.6.47 da VRAM con las filas del driver a las IOSurface de 64 B por fila. `37-acc-pitch` PASS: 0 texturas de WindowServer por la copia P3 a causa del pitch.
- **Rechazar solo lo que rechaza el driver de referencia** (norma de Isaac del 17-dic):
  - Quitados los topes y tablas fijas propios (filas T1–T17 de la auditoría): libnvg_abi, puentes nativos, NVGMetal, NVGGL y kexts. NVGA 0.6.45 deja que el RM decida la VRAM, sin tope de 2 GiB. XnuNvgRM admite 1024 clientes.
  - libnvg_abi deja decidir al RM (filas R2–R12 de la auditoría). R4, R8, R10 y R11 están validados en GPU con final19.
- **Comportamientos del driver de referencia** ([docs/COMPORTAMIENTOS-REFERENCIA.md](docs/COMPORTAMIENTOS-REFERENCIA.md)): lectura de todo su historial público 1.x–3.x en sala limpia (215 filas: C-xxx, SEL-xxx y AIR-xxx). Unas 42 filas arregladas (intrínsecos AIR, reflexión, vistas, heaps) y unas 30 que ya funcionaban, cada una con su sonda.
- B6: `loginwindow` (root, proceso de plataforma de Apple) usa NVGMetal. B5: `recover_probe --fault` PASS en la GPU (`k1-results/b6-g1-20261217`).
- `tools/pixeles` (píxeles de apps reales) y la captura de shaders rechazados (`tools/refused_shaders.sh`) se usan en cada entrega.

**Disco interno (B1/B4):** está preparado (el `plan` pasa), pero no se instala por ahora (Isaac, 17-dic). Mientras tanto se sigue mejorando el driver desde el USB.

**Lo que falta:** la lista única está en [docs/AUDITORIA-REFERENCIA.md](docs/AUDITORIA-REFERENCIA.md). Los estados anteriores (13-dic a la mañana del 17-dic) están en [docs/historico/ESTADO-13-15DIC.md](docs/historico/ESTADO-13-15DIC.md).

**Límites conocidos:**
- El driver exige filas de 128 B en imágenes lineales. Lo cubre NVGA 0.6.43+; quedan superficies por P3 por otras causas. Siguen los rechazos `IMPORT_OBJECT_FROM_FD` (0x3d06) en WindowServer.
- PCIe va a x8 8 GT/s y el puerto no admite ASPM L1.
- Safari no tiene GPU: su sandbox no deja mapear código de `/Library/GPUBundles`.
- RT de Metal (15/16) está en pausa y no se anuncia. `raster_order_group` sigue fallando.
- CUDA: algunos kernels cuantizados de llama.cpp fallan (f8_e4m3 MUL_MAT, TOP_K_MASK f16). El NVML de NVIDIA no encuentra la GPU desde un programa nativo; por defecto sirve el propio.

**Nada se da por operativo sin validación física**; lo experimental va detrás de un selector.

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
- **Puerta de seguridad**: todo es inerte salvo con `xnvg=1` (perfil K1 del USB). Hoy el disco interno no se toca; con B1/B4 llevará `xnvg=1 xnvgguard=1` y la guardia de arranque.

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

**Firma B2** (para arrancar con AMFI encendido, [docs/B2-AMFI.md](docs/B2-AMFI.md)). Una sola vez se crea la CA propia y el kext ancla con `bash tools/make_amfi_anchor.sh --amfianchor <checkout de AMFIAnchor>`. Las claves quedan en `~/xnu-nvg-signing` y el script imprime la huella de la hoja. Después, con cada build:

```bash
cd ~/xnu-nvg && H=<huella de la hoja> && K=~/xnu-nvg-signing/signing.keychain-db \
&& bash metal/install/nvgmetal_elfsign.sh build/nvgmetal/install/NVGMetal.bundle "$H" "$K" \
&& bash tools/install/b2_sign_extra.sh build/<tanda> "$H" "$K"
```

`nvgmetal_elfsign.sh` crea un gemelo Mach-O firmado por cada ELF de NVIDIA (el ELF no se modifica) y vuelve a firmar el bundle. `b2_sign_extra.sh` firma NVGGL, NVGGL.loader, libnvggl_nv, nvggl_publish, libnvg_vulkan y NVGVideoDecoder de la carpeta de la tanda.

## 4. Cómo se instala y se arranca

**Orden vigente (Isaac, 17-dic):** primero se arranca desde el **USB K1** (OpenCore separado, F12). Las extensiones de sistema nuevas solo se habilitan así. Cuando el USB funcione, se pasa al **disco interno** (B1/B4). Reiniciar siempre **desde el menú Apple**: los apagados forzados dañan APFS. Todo lo que pide reiniciar va junto en un único reinicio. La guía completa, con pruebas, recogida y vuelta atrás, es [docs/K1-PLAN.md](docs/K1-PLAN.md).

**1. Una vez, el firmware GSP** (se copia verificado por SHA-256 a `/Library/Application Support/xnu-nvg/firmware/620.70.06/`):
`sudo ~/xnu-nvg/kernel/k1/install_firmware.sh ~/Downloads/NVIDIA-Linux-x86_64-620.70.06.run`

**2. Instalar una tanda** (una carpeta `build/<tanda>` con lo que haya de `nvga/`, `nvgfb/`, `nvgmetal/`, `nvggl/`, `vtplugin/`, `nvgrm/` y `nvgdisplay/`). Cada instalador guarda copia y su línea de vuelta atrás en `build/<tanda>/vuelta-atras.txt`:

```bash
cd ~/xnu-nvg && sudo tools/tanda_final.sh instalar build/<tanda>
```

- Si la carpeta trae kexts (`nvga`, `nvgfb`, `nvgrm`), escribe XnuNvgRM y NVGDisplay en el USB con el perfil K1 (`kernel/k1/k1_usb.sh k1`) y pide reiniciar con F12 → USB.
- Si solo trae piezas de usuario (como `final13`: NVGMetal, NVGGL y VT), no hay que reiniciar: basta con volver a abrir las apps. WindowServer toma el bundle nuevo en el siguiente arranque.
- Vuelta atrás: `sudo tools/tanda_final.sh vuelta-atras build/<tanda>`, o arrancar sin el USB.

**3. B2 en el USB (AMFI encendido)**, después del paso 2, porque `k1_usb.sh` reescribe los boot-args. La EFI del USB tiene que estar montada en escritura:

```bash
cd ~/xnu-nvg && sudo tools/install/b2_usb.sh /Volumes/EFI
```

El script pone Lilu → AMFIAnchor → AnchorInjector, desactiva AMFIPass y quita `amfi_get_out_of_my_way` y `amfi=` de los boot-args. Deja `config.plist.antes-b2` como vuelta atrás. El comando exacto de cada arranque está en el `LEEME.md` de su carpeta `k1-results/reinicioN-prep` (el último es `reinicio7-prep`).

**4. Disco interno (B1/B4, en espera: Isaac 17-dic, no por ahora).** `tools/install/xnvg_interno.sh plan DIR` no cambia nada y ya pasa en el Mac. `sudo tools/install/xnvg_interno.sh instalar DIR --confirmo-disco-interno` copia los 4 kexts a `/Library/Extensions` y a la auxKC, instala la guardia de arranque y añade `xnvg=1 xnvgguard=1` al `config.plist` interno. La guardia deja el driver inerte tras dos arranques sin escritorio estable (`-xnvgoff` = un arranque sin driver). Vuelta atrás: `sudo tools/install/xnvg_interno.sh vuelta-atras`. Detalle en [docs/B1-B4-INTERNO.md](docs/B1-B4-INTERNO.md).

**Instalación pieza a pieza** (si hace falta cambiar solo una): `kernel/accel/kext/install_auxkc.sh install build/nvga`, `kernel/nvgfb/mac/aux_nvgfb.sh install build/nvgfb/target/NVGFramebuffer.kext`, `metal/install/nvgmetal_install.sh install build/nvgmetal/install/NVGMetal.bundle` y, en el USB, `kernel/k1/k1_usb.sh k1 build/nvgrm --display build/nvgdisplay <punto de montaje>` (comprueba que es un USB externo y no el disco de arranque). Todos van con `sudo`.

**5. Vulkan para apps de terceros** (opcional; no toca NVGMetal ni WindowServer): `sudo tools/vulkan-apps.sh --install`. Instala el ICD de NVIDIA para el loader de Khronos y redirige el MoltenVK que traen las apps (Minecraft, SDL) a ese loader. Afecta a las apps que se abran después. `--status` muestra el estado y `--remove` lo quita.

**6. CUDA para programas nativos** (opcional, no prioritario):
- `tools/cuda-toolkit.sh` descarga cudart, NVRTC y cuBLAS de CUDA 12.9 (wheels oficiales de NVIDIA en PyPI, con SHA-256) junto al driver.
- `native/cuda/build_cuda_dylib.sh` crea `libcuda.dylib` y sus hermanas.
- `tools/cuda-llama.sh deps|build|run` compila y prueba llama.cpp. Las pruebas en la GPU van con el cerrojo `~/xnu-nvg-work/.gpu-lock`.

**Después de arrancar:**
- Pruebas: `tools/tanda_final.sh pruebas` (k1_diario + `tools/tanda/NN-*.sh`).
- Píxeles de apps reales: `tools/tanda_final.sh apps`.
- Estado: `ioreg -rxw0 -c XnuNvgRM | grep xnvg-`.
- Recogida: `tools/k1_collect.sh 45`.

**Boot-args** (los pone el perfil K1 del USB; con B2, `b2_usb.sh` quita los de AMFI): `-nvkmsnosmooth ipc_control_port_options=0 -v keepsyms=1 debug=0x100 xnvg=1 xnvgcrumb=1`. Solo `xnvg=1` es imprescindible; los demás son de diagnóstico. Todo lo validado va por defecto:
- BAR1 se coloca por `_CRS` del puente. `xnvgbar1=0x7c00000000` lo fuerza a mano.
- Van por defecto el sueño y el despertar, el PAT write-combining, el copy engine, la gamma, HDR, la rotación y ASPM L1.
- Con `xnvg=1` se encienden NVGA, NVGAccelerator y NVGFB.

Interruptores (`=0` apaga): `xnvgpm`, `nvgpatwc`, `nvgace`, `nvgfbgamma`, `nvgfbhdr`, `nvgfbxform`, `nvgaspm`, `nvga`, `nvgaccel`, `nvgfb`, `nvgfbearly`, `nvgahold` y `nvgadesk`. En NVG-MTL, los opt-in (apagados) son `NVG_PAGER`, `NVG_PAGEABLE`, `NVG_VRAM_GATE` y `NVG_RECOVER`. Por defecto (`=0` apaga): `NVG_TEXEL_BUFFER`, `NVG_DONE_SPIN_US` y `NVG_TESSELLATION`.

## 5. Pruebas

- **CI de host** (`.github/workflows/host-tests.yml`, Linux, sin GPU): ABI y runtime, `nvg-core` de NVGMetal, NVGA (núcleo, RM, vtables), NVGFB contra las cabeceras KAPI, `ukc` con ASan/UBSan, UVM y conformidad de la capa XNU contra el RM real como Mach-O. En local: `bash kernel/accel/host/run_host.sh`, `bash kernel/nvgfb/host/run_host_tests.sh <ogkm> <out>`, `sh metal/core/test_core.sh`, `bash tools/build-independent.sh test`.
- **En la tarjeta** (solo K1): `tools/tanda_final.sh pruebas` (k1_diario + `tools/tanda/NN-*.sh`, una línea `CHECK PASS|FAIL|SKIP` por función en `k1-results/tanda-<fecha>/checks.txt`), `tools/k1_metaltest.sh` (MetalTest), `tools/k1_oracles.sh` (oráculos de layouts y teselación, atómicos), runners de `s145/`, `s148/`, `kernel/k1/`. Los resultados quedan en [k1-results/](k1-results).
- **Píxeles de apps reales** (en el Mac, con el cerrojo `~/xnu-nvg-work/.gpu-lock`): `tools/pixeles/apps_pixeles.sh [escenas]` deja `k1-results/pixeles-<fecha>/checks.txt` ([tools/pixeles/README.md](tools/pixeles/README.md)). Test de host: `sh tools/pixeles/test_pixeles.sh`.
- **Shaders rechazados en apps**: `tools/refused_shaders.sh recoger` (Mac) y `tools/refused_shaders.sh repetir <air2nvvm> <dir>` (nube).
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

[docs/INDICE.md](docs/INDICE.md) clasifica toda la documentación. Lo esencial: [docs/K1-PLAN.md](docs/K1-PLAN.md) (instalar, arrancar, probar, volver atrás), [docs/AUDITORIA-REFERENCIA.md](docs/AUDITORIA-REFERENCIA.md) (lista única de lo que falta), [docs/B1-B4-INTERNO.md](docs/B1-B4-INTERNO.md), [docs/B2-AMFI.md](docs/B2-AMFI.md) y [docs/B5-RECONSTRUIR.md](docs/B5-RECONSTRUIR.md) (disco interno, AMFI, recuperación tras Xid), [docs/COMPORTAMIENTOS-REFERENCIA.md](docs/COMPORTAMIENTOS-REFERENCIA.md) (historial del driver de referencia en sala limpia), [CHANGELOG.md](CHANGELOG.md), [docs/PARIDAD-PORCENTAJE.md](docs/PARIDAD-PORCENTAJE.md) (% por kext), [docs/PENDIENTES.md](docs/PENDIENTES.md) (inventario del 14-dic, superado), [docs/PARIDAD-REFERENCIA.md](docs/PARIDAD-REFERENCIA.md) (comparación funcional con el driver de referencia), [docs/ADAPTADORES.md](docs/ADAPTADORES.md) (norma adaptar-no-reimplementar), [docs/RAMAS-INTEGRADAS.md](docs/RAMAS-INTEGRADAS.md) (qué se integró de cada rama).

## 8. Reglas del proyecto

- Nunca simular GPU, RM, fences ni extensiones; nunca quitar validaciones; nunca anunciar capacidades que no existen.
- No parchear bibliotecas de NVIDIA ni modificar WindowServer. NVKMS y el RM 620.70.06 van sin modificar; nuestra capa es solo XNU.
- Nada operativo sin validación física; lo experimental, tras un selector y apagado por defecto.
- No se distribuye ningún binario de NVIDIA. El paquete 620.70.06 se descarga y extrae en local (`prepare_driver.py`, SHA-256 fijado); el código abierto de NVIDIA (MIT) se clona en la etiqueta 620.70.06.
- Licencia preferida Apache-2.0; no se copia código GPL. El driver de referencia es solo guía de comportamiento, salvo lo escrito por nosotros.
