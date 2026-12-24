# XNU-NVIDIA-GRAPHICS (XNU-NVG)

Pila de controladores NVIDIA **propios de XNU** para macOS x86_64 (OpenCore) sobre una RTX 5050 (Blackwell, GB207).
El build usa **NVIDIA 620.85.02** (RM, NVKMS, UVM, ICD Vulkan y compilador), que arranca y pasa las pruebas en la RTX 5050 desde reinicio15 (21-dic). 620.70.06 queda como base anterior seleccionable.

**No hay ninguna versión publicada todavía**: para instalar hay que compilar (sección 3). El proyecto le pone encima
solo **adaptadores** a XNU: nuestro código no reimplementa lo que NVIDIA ya ofrece ([docs/ADAPTADORES.md](docs/ADAPTADORES.md)).
Sin Mesa NVK/NAK y sin la referencia en producción. Objetivo: escritorio acelerado y juegos Metal con el driver propietario.

Rama de trabajo: **`claude/nvga-24H241`** (macOS Sequoia 15.8.3, build 24H241). Hardware de referencia: Ryzen 5 5500, RTX 5050, monitor MSI MP242L.

## 1. Estado (24-dic-2026)

Historia completa por fecha: [CHANGELOG.md](CHANGELOG.md). Toda cifra de este README es de GPU (medida en la tarjeta) salvo que diga «host», y lleva su versión del driver; una cifra de 620.70.06 no vale para 620.85.02. Migración y límites: [NVIDIA 620.85.02](docs/NVIDIA-620-85.02.md). Web del proyecto: [`site/`](site/index.html) (GitHub Pages desde `main`).

**Arranque actual: `reinicio24`** (24-dic 00:30Z, desde el USB K1, NVIDIA 620.85.02; f150e897). Isaac confirma que arranca y se ve bien.
- Antes de instalar: sondas 52/0/0 y `vramgate` PASS (`k1-results/reinicio24-pre/`). Arrancado: 0 Xid, 0 pánicos (`k1-results/reinicio24-post/`).
- **La tanda completa no se ha corrido en este arranque.** La última completa es la de reinicio20: 83 PASS, 0 FAIL, 10 SKIP, 0 Xid (22-dic).
- Driver refactorizado: los ficheros grandes de NVGMetal y NVGA van repartidos y los arranques usan un solo `tools/reinicio.sh`.
- **Encendido:** HDR (`nvgfbhdr=1`) y color a 10 bits. **Apagado:** HiDPI y audio HDMI.
- CUDA repetido en este arranque (24-dic 02:06Z): el ejemplo de la guía 1 048 576/1 048 576 y `test-backend-ops` de llama.cpp 24 832/24 832, 0 Xid (registros en el Mac, sin subir al repo). No es la tanda CUDA completa.
- llama.cpp genera a ~39 tokens/s (modelo 9B, compilado sin cambios, `sm_90` y `sm_120a`). Una carga grande en Basalt (~15 GiB fijados) no cerró la sesión ni dio Xid (una sola prueba).
- Con la VRAM casi llena, imágenes y buffers van a memoria del sistema.

**Abierto** (no cuenta como validado):

| Punto | Estado (24-dic) |
|---|---|
| Ajustes → Pantallas con HDR | no carga; arreglo 78ab027b sin instalar |
| No Man's Sky con MetalFX | no entra al mundo; arreglo 19dd6615 sin probar |
| Cuadros negros en Strata | causa sin determinar |
| Cambio de Hz o resolución, gamma y vídeo | sin probar en reinicio24 |
| HiDPI | apagado, sin probar |
| Audio HDMI | apagado; el sonido no funciona |
| Recuperación del escritorio tras un fallo de GPU | sin probar |
| Brave con GPU lento (14-16 fps frente a 63-73, 22-dic) y CUPTI | sin resolver |

- **Motores con CUDA:** `tools/xnvg-cuda` compila un proyecto CUDA sin cambiarlo ([docs/OTROS-MOTORES.md](docs/OTROS-MOTORES.md)). Comparación de [Basalt, Strata y PolyStrata con el mismo modelo](docs/OTROS-MOTORES.md#basalt-strata-y-polystrata-con-el-mismo-modelo): archivos distintos, calidad sin medir y Basalt experimental.
- **Sin validar físicamente** (falta hardware o prueba): ASPM, reset de canal, detach, VRR, rotación, borrado de VRAM, multi-head y multi-GPU.
- En reinicio17 se probaron tile shading (también MSAA), convolución de MPSGraph (15/15) y las siete librerías CUDA opcionales con una prueba básica ([docs/OTROS-MOTORES.md](docs/OTROS-MOTORES.md)).
- Durante el arranque se ve negro, sin la manzana: el RM no entrega pantalla de arranque.
- **CUDA y OptiX** (tanda completa, reinicio15, 620.85.02): 37 PASS, 0 FAIL, 0 Xid; `test-backend-ops` 14 980 OK; Qwen3.5-9B con 33/33 capas a ~53 tokens/s.
- **Ray tracing de Metal** (620.85.02): 58/58 en GPU, por defecto en las apps que crean estructuras de aceleración.
- Lo pendiente está en [docs/PENDIENTES.md](docs/PENDIENTES.md) y lo decidido sin Isaac, en [docs/DECISIONES-22DIC.md](docs/DECISIONES-22DIC.md).
- **Probado por Isaac:** en reinicio16b, Ajedrez, un vídeo y el nombre RTX 5050 en Acerca de este Mac; Asphalt 8 en reinicio15. Multimonitor y multi-GPU no se pueden probar porque no hay hardware.
- El arranque anterior, reinicio14 (620.70.06, final49), arrancó sin pánicos ni Xid. Trajo el dispositivo Metal perezoso, DDC/CI por el RM y el copy engine sin staging. Sus regresiones (vídeo de Angry Birds y Ajedrez) están arregladas.
- **Instalación con un solo comando:** `xnvg`, con paquete `.tar.gz`/`.pkg` (sección 4). Sin publicar y aún sin probar de principio a fin en el Mac.
- **Minecraft** llega a ~1000 FPS (620.70.06, contador del juego visto por Isaac el 20-dic; no constan resolución, ajustes ni escena; el monitor es de 99 Hz).
- **No Man's Sky** sigue con la malla de bloques de 8 px sobre la geometría.
**Qué funciona hoy en la RTX 5050** (validado en la tarjeta). Salvo donde diga 620.85.02, las cifras de este bloque se midieron con 620.70.06 y no se han repetido como tales. Solo hay un monitor (99 Hz) y una tarjeta:
- **Escritorio acelerado.** WindowServer compone con NVG-MTL, AMFI está encendido (B2) y no hay pánicos ni Xid. Funcionan:
  - el cambio de Hz en caliente;
  - la gamma por el display pipe (Night Shift);
  - la rotación, el sueño y el DPMS;
  - BAR1 automático con write-combining y el cursor por hardware.
- **Memoria.** Las IOSurface de 64 B por fila van con las filas de 128 B que pide el driver. En reposo, las apps devuelven la memoria aparcada (VRAM en reposo 1202 MiB, antes 3082). El RM decide la VRAM, sin topes propios.
- **Metal.**
  - Se anuncian Metal3 y ARGBUF Tier2 (validados con MetalTest m37), además de SAMPLES_2/8, VERTEX_AMPLIFICATION, SAMPLE_POSITIONS y DYNAMIC_LIBRARIES.
  - Pasan compute 63/63, reflexión 25/25, ICB, argument buffers, teselación, MetalFX espacial y el puente MetalFX→DLSS (SR y DLAA).
  - Mesh y la recuperación tras Xid (B5) ya van por defecto en las apps; WindowServer los toma con `=1`.
  - Se han arreglado los selectores de macOS 15 y unas 42 filas del historial del driver de referencia ([docs/COMPORTAMIENTOS-REFERENCIA.md](docs/COMPORTAMIENTOS-REFERENCIA.md)).
- **Shaders.** La ruta AIR → NVVM → compilador de NVIDIA traduce los de WindowServer, las apps y No Man's Sky, incluidos los phi de texturas y samplers de argument buffers. Los shaders rechazados se guardan para repetirlos (`tools/refused_shaders.sh`).
- **OpenGL de NVIDIA en todo el sistema** (NVGGL): Ajedrez, WebGL de Firefox, y Brave por ANGLE Metal.
- **Vulkan propietario para cualquier app** (`tools/vulkan-apps.sh`): vkcube por el loader de Khronos y Minecraft 26.4.1 con su MoltenVK redirigido (620.70.06: 145 FPS vistos en pantalla el 18-dic; no constan resolución, ajustes ni escena). La presentación tiene FIFO real (un cuadro por refresco), MAILBOX e IMMEDIATE.
- **Juegos y apps.** Funcionan Asphalt 8, Angry Birds (con el vídeo de Apple Arcade sin parpadeo), No Man's Sky (entra al mundo), Minecraft, Vista Previa, QuickTime, TextEdit, Calculadora, Ajustes y la app de Claude. La captura de pantalla también funciona: el status del RM llega tal cual a screencaptureui.
- **Vídeo.** Decodificación H.264/HEVC por NVGVideo (VT) con los cuadros idénticos al software.
- **CUDA completo** (sobre 620.85.02: 37 PASS, 0 FAIL, 0 Xid; [docs/CUDA-UVM.md](docs/CUDA-UVM.md)):
  - la API del driver, la memoria gestionada, IPC, cudart, NVRTC, cuBLAS, nvJitLink, OptiX e interop con Vulkan;
  - el NVML de NVIDIA (memoria, temperatura y potencia);
  - `libcuda.dylib` para programas nativos;
  - llama.cpp con Qwen3.5-9B: 33/33 capas en GPU con memoria unificada, ~53 tokens/s; `test-backend-ops` 14 980 OK.
- **Seguridad.** Root solo puede usar el driver si es un proceso de plataforma de Apple (B6). La guardia de arranque y la instalación en el disco interno (B1/B4) están preparadas.

**Lo que aún no está implementado o falta validar.** La lista única, fila a fila, está en [docs/AUDITORIA-REFERENCIA.md](docs/AUDITORIA-REFERENCIA.md); ordenado por lo que lo bloquea, en [docs/PENDIENTES.md](docs/PENDIENTES.md).
- Pantalla:
  - multi-monitor y surround;
  - DSC y modos que necesitan compresión;
  - HiDPI sobre el panel completo (en código, `nvgfbhidpi=1`, sin probar);
  - DSR;
  - controles de color (en código, sin probar);
  - brillo por DDC/CI: probado una vez a ojo (22-dic, un monitor por HDMI, 30→80→30); la relectura tras escribir dio el valor viejo, sin causa conocida. Sin probar por DisplayPort ni con apps de terceros;
  - gamma de la ventana de inicio de sesión;
  - monitor conectado en caliente tras arrancar sin ninguno;
  - DPMS apagado de verdad;
  - HDR (en código, apagado: `nvgfbhdr=1`; sin probar en GPU);
  - VRR.
- Acelerador:
  - multi-GPU;
  - captura medida con ScreenCaptureKit, Meet y Discord (la prueba A4 necesita el permiso de Grabación de pantalla para Terminal);
  - Xid 69 de Control Center y SecurityAgent;
  - desalojo de residencia;
  - quedan rechazos `IMPORT_OBJECT_FROM_FD` (0x3d06) en WindowServer.
- Metal:
  - ray tracing: desenfoque de movimiento (NVIDIA no lo da con ray query);
  - texturas dispersas;
  - mapas de tasa de rasterización;
  - `presentedTime`;
  - otras familias que aún no se anuncian;
  - selectores SPI de CoreImage;
  - apps con SDK anterior a 11;
  - Metal 4 (solo existe en macOS 26, y el proyecto sigue en 15.8.3).
- Juegos: en No Man's Sky queda una rejilla sobre la imagen. DLSS Ray Reconstruction solo está validado en la sonda, no en juegos. Frame Generation no se hará.
- Otros:
  - Safari no tiene GPU (su sandbox no deja mapear código de `/Library/GPUBundles`);
  - el GL de Apple sobre NVGMetal (respaldo) está sin medir;
  - sonido por HDMI/DP (no funciona) y volumen de audio de pantalla;
  - PCIe va a x8 8 GT/s y el puerto no admite ASPM L1;
  - no hay RTD3;
  - el arranque desde el disco interno (B1/B4) está preparado, pero no se instala por ahora.

**Nada se da por operativo sin validación física**; lo experimental va detrás de un selector.

## 2. Cómo funciona

Nombres cortos (solo al hablar; el código y los bundles conservan los largos):

| alias | componente | qué es | dónde |
|---|---|---|---|
| **NVG-RMP** | `XnuNvgRM.kext` (NVGRM + NVGUVM) | El RM y `nvidia-uvm` oficiales de la versión seleccionada, compilados **sin cambios** como Mach-O de kernel + la capa XNU (`nvxnu_*`, `ukc`: nuestra capa Linux mínima, Apache-2.0). El build nuevo selecciona 620.85.02; 620.70.06 sigue siendo el baseline probado físicamente. Publica `XnuNvgRM` y `XnuNvgRMT` (transporte `xnvg-v1`), carga GSP, redimensiona BAR1 y lee PAT/PCIe | `kernel/xnu`, `kernel/k0c`, `kernel/k1`, `kernel/uvm` |
| **NVG-DSP** | `NVGDisplay.kext` | NVKMS oficial de la versión seleccionada (620.85.02 por defecto; 620.70.06 baseline físico) sin modificar sobre XNU (modos, EDID, flips por la KAPI) | `kernel/display` |
| **NVG-FBR** | `NVGFramebuffer.kext` | `IOFramebuffer` de macOS sobre la KAPI de NVKMS: modos por EDID, vblank, flips, cursor HW, gamma | `kernel/nvgfb` |
| **NVG-ACC** | `NVGAccelerator.kext` (NVGA) y `NVGAControl.kext` | `IOAccelerator` en sala limpia sobre `IOAcceleratorFamily2`: lo que WindowServer, IOSurface y Metal abren. Superficies en VRAM, copy engine, cola de flips hacia NVG-FBR. `nvga_ctl` es su herramienta de diagnóstico | `kernel/accel` |
| **NVG-MTL** | `NVGMetal.bundle` (en `/Library/GPUBundles`) | Plugin Metal: frontal Objective-C + `nvg-core` (C): colas, command buffers, texturas, sincronización, render, presentación de IOSurface | `metal/` |
| **NVG-AIR** | `air2nvvm` | Única ruta de shaders: **AIR → NVVM → compilador de NVIDIA → S3** (`VK_KHR_pipeline_binary`), en el mismo proceso | `shader/nvvm_graphics` |
| runtime | `libnvg_abi`, `libnvg_vulkan` | Carga las bibliotecas ELF/Linux del driver propietario (ICD Vulkan, compilador) dentro de procesos macOS y traduce su ABI y sus ioctl del RM a `XnuNvgRMT` | `native/` |
| extras | NVGGL (el OpenGL de NVIDIA en las apps), Vulkan para apps (`libnvg_vkapps` + redirección de MoltenVK), NVGVideo (Vulkan Video), CUDA (`native/cuda`), puente MetalFX→NGX/DLSS, audio HDMI/DP, selección de GPU | `gl/`, `native/`, `metal/video`, `metal/core`, `kernel/audio`, `kernel/gpusel` | [docs/INDICE.md](docs/INDICE.md) |

Camino de un fotograma:

```
App Metal ─► NVG-MTL ─► NVG-AIR (AIR→NVVM→S3) ─► ICD Vulkan propietario (ELF, en proceso)
                │                                        │ ioctl del RM (libnvg_abi)
                │ IOSurface                              ▼
WindowServer ─► NVG-ACC ───────────────────────────► NVG-RMP (RM/UVM 620.85.02 objetivo) ─► GPU (GSP)
                │ flip
                ▼
          NVG-FBR ─► NVG-DSP (NVKMS 620.85.02 objetivo) ─► monitor
```

- **NVG-RMP** es el único que toca la tarjeta. NVG-DSP, NVG-ACC y el runtime de usuario piden todo al RM por sus tablas de operaciones y por `XnuNvgRMT`.
- **NVG-FBR y NVG-ACC deben ir en el auxKC** (dependen de `IOGraphicsFamily` e `IOAcceleratorFamily2`, que viven en el System KC; OpenCore no puede inyectarlos). NVG-RMP y NVG-DSP entran por OpenCore desde el USB.
- **Puerta de seguridad**: todo es inerte salvo con `xnvg=1` (perfil K1 del USB). Hoy el disco interno no se toca; con B1/B4 llevará `xnvg=1 xnvgguard=1` y la guardia de arranque.

## 3. Cómo se construye (en el Mac, solo CPU)

Requisitos: macOS Intel con SDK 26+ (Command Line Tools), MacPorts (LLVM 20, xz, zstd, Python 3.9+). Detalle: [docs/BUILD-INDEPENDIENTE.md](docs/BUILD-INDEPENDIENTE.md).
Los kexts y el código Objective-C **no se compilan en la nube**.

Primera vez (rama de trabajo `claude/nvga-24H241`; prepara las fuentes OGKM, descarga y verifica el runfile y el firmware de NVIDIA 620.85.02, obtiene Vulkan-Headers 1.4.370 y compila runtime, air2nvvm y los componentes compatibles. No instala ni carga nada):

```bash
git clone --branch claude/nvga-24H241 https://github.com/TheFormidable/xnu-nvg.git ~/xnu-nvg
cd ~/xnu-nvg
export NVG_DRIVER_VERSION=620.85.02
bash tools/build-independent.sh all --install-tools
```

El orquestador fija OGKM al tag/commit de NVIDIA 620.85.02 y coloca sus fuentes en `vendor-local/ogkm-620.85.02`; las bibliotecas y el firmware extraídos quedan en `vendor-local/620.85.02`. Para reproducir el baseline anterior, selecciona explícitamente `NVG_DRIVER_VERSION=620.70.06`.

Recompilar componentes por separado (en un checkout ya preparado; los directorios de salida bajo `build/` son libres):

```bash
cd ~/xnu-nvg
T=vendor-local/ogkm-620.85.02
bash kernel/k1/build_kext.sh "$T" build/nvgrm --uvm
bash kernel/display/build_kext.sh "$T" build/nvgrm build/nvgdisplay
bash kernel/nvgfb/build_kext.sh target "$T" build/nvgfb
bash kernel/accel/kext/build_kext.sh "$T" build/nvga
bash kernel/accel/control/build_kext.sh "$T" build/nvgacontrol
bash metal/frontal/build_macos.sh build/nvgmetal
bash metal/install/make_bundle.sh build/nvgmetal build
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

### Instalación fácil (un comando)

Requisitos: macOS 15.8.3 (24H241), una sola GeForce RTX 50 (Blackwell; probada la RTX 5050) y el USB de OpenCore conectado (`sudo tools/xnvg comprobar` lo verifica sin instalar; notas de la versión previa en [docs/NOTAS-v0.1.0.md](docs/NOTAS-v0.1.0.md)). Para el build objetivo, usa `NVIDIA-Linux-x86_64-620.85.02.run` (el extractor verifica su SHA-256 y obtiene el firmware sin ejecutar el instalador). El arranque actual ya va sobre 620.85.02; el paquete en sí está sin probar en el Mac.

- **Con un paquete** (todavía no hay ninguno en GitHub Releases; se hace con `tools/compilar.sh`): doble clic en `xnu-nvg-<versión>.pkg`. No tiene Developer ID ni está notarizado por Apple, así que Gatekeeper lo bloquea: hay que permitirlo en Ajustes › Privacidad y seguridad › «Abrir igualmente». O bien
  `tar -xzf xnu-nvg-*.tar.gz && cd xnu-nvg-*/ && sudo ./instalar.command`
- **Desde el repositorio** (tras compilar, sección 3): `sudo tools/xnvg instalar`

El paquete no lleva nada de NVIDIA. Al instalar, `tools/nvidia.sh` toma el `.run` oficial de Descargas (o lo baja de NVIDIA, ~400 MB), comprueba su SHA-256 y saca de él las bibliotecas y el firmware. Al instalar aceptas la licencia de NVIDIA para esos archivos. AMFI queda encendido: el instalador crea una clave de firma propia de cada Mac, firma con ella y añade AMFIAnchor al USB (sin Xcode ni Python).

Luego reinicia desde el menú Apple, pulsa F12 y elige la USB. Todo lo demás lo hace `xnvg`:

| Orden | Qué hace |
|---|---|
| `xnvg estado` | diagnóstico en verde, amarillo y rojo: GPU, kexts, Metal, GL, vídeo, Vulkan, firmware, Xid, boot-args y ajustes forzados |
| `xnvg informe` | un `.tar.gz` en el Escritorio con estado, registros, Xid y caídas, sin número de serie, usuario ni direcciones MAC |
| `xnvg normal` | quita los ajustes `NVG_*` forzados de `env.txt` y deja los valores validados |
| `sudo xnvg volver` | vuelve a la versión anterior |
| `sudo xnvg quitar` | quita todo (el USB vuelve a su perfil guardado) |

Si algo va mal, no hace falta terminal: F12 y el disco interno arranca sin el driver. Comprueba antes de cambiar nada (macOS 24H241, GPU RTX 50, USB con OpenCore y Lilu, sumas SHA-256 del paquete, USB escribible) y escribe solo los boot-args y AMFI en el `config.plist` del USB, con copia. Para hacer el paquete en el Mac: `tools/paquete.sh build/reinicioN-usb VERSIÓN` (crea `.tar.gz`, `.pkg` y sus sumas en `build/paquete/`). Prueba sin Mac: `tools/install/test_xnvg.sh`.

### Compilar el paquete (un comando, cualquier Mac Intel)

No hace falta GPU, Homebrew, MacPorts ni ninguna máquina concreta, solo Xcode 26 (o sus Command Line Tools). Las herramientas (LLVM 20, zstd, xz, cmake, Python) se bajan ya compiladas a `vendor-local/toolchain`, junto con las fuentes de NVIDIA, Vulkan y el `.run` de NVIDIA, y no se instala nada en el sistema:

```bash
git clone --branch claude/nvga-24H241 https://github.com/TheFormidable/xnu-nvg.git && cd xnu-nvg && tools/compilar.sh
```

Termina con `COMPILAR PASS build/paquete/xnu-nvg-<versión>.tar.gz`; el `.pkg` y las sumas quedan en la misma carpeta. Si en `~/xnu-nvg-signing` hay una cadena B2 (`tools/make_amfi_anchor.sh`), firma con ella y AMFI queda encendido. Si no, firma ad hoc y `xnvg instalar` pone AMFI apagado en boot-args. Sin Mac: en GitHub, Actions › «Compilar paquete» › Run workflow (runner Intel de GitHub). El runner solo comprueba que compila: no sube ni publica el paquete. El paquete no lleva bibliotecas ni firmware de NVIDIA.

### Instalación pieza a pieza (desarrollo)

**Orden vigente (Isaac, 17-dic):** primero se arranca desde el **USB K1** (OpenCore separado, F12). Las extensiones de sistema nuevas solo se habilitan así. Cuando el USB funcione, se pasa al **disco interno** (B1/B4). Reiniciar siempre **desde el menú Apple**: los apagados forzados dañan APFS. Todo lo que pide reiniciar va junto en un único reinicio. La guía completa, con pruebas, recogida y vuelta atrás, es [docs/K1-PLAN.md](docs/K1-PLAN.md).

**1. Una vez, el firmware GSP de 620.85.02** (se verifica el SHA-256 publicado por NVIDIA, se extraen los blobs sin ejecutar el instalador y se genera el manifiesto):

```bash
cd ~/xnu-nvg
python3 prepare_driver.py --version 620.85.02 --download
sudo kernel/k1/install_firmware.sh 620.85.02
```

**2. Instalar una tanda** (una carpeta `build/<tanda>` con lo que haya de `nvga/`, `nvgfb/`, `nvgmetal/`, `nvggl/`, `vtplugin/`, `nvgrm/` y `nvgdisplay/`). Cada instalador guarda copia y su línea de vuelta atrás en `build/<tanda>/vuelta-atras.txt`:

```bash
cd ~/xnu-nvg && sudo tools/tanda_final.sh instalar build/<tanda>
```

- Si la carpeta trae kexts (`nvga`, `nvgfb`, `nvgrm`), escribe XnuNvgRM y NVGDisplay en el USB con el perfil K1 (`kernel/k1/k1_usb.sh k1`) y pide reiniciar con F12 → USB.
- Si solo trae piezas de usuario (como `finalNN`: NVGMetal, NVGGL y VT), no hay que reiniciar: basta con volver a abrir las apps. WindowServer toma el bundle nuevo en el siguiente arranque.
- Vuelta atrás: `sudo tools/tanda_final.sh vuelta-atras build/<tanda>`, o arrancar sin el USB.

**3. B2 en el USB (AMFI encendido)**, después del paso 2, porque `k1_usb.sh` reescribe los boot-args. La EFI del USB tiene que estar montada en escritura:

```bash
cd ~/xnu-nvg && sudo tools/install/b2_usb.sh /Volumes/EFI
```

El script pone Lilu → AMFIAnchor → AnchorInjector, desactiva AMFIPass y quita `amfi_get_out_of_my_way` y `amfi=` de los boot-args. Deja `config.plist.antes-b2` como vuelta atrás. El comando exacto de cada arranque está en el `LEEME.md` de su carpeta `k1-results/reinicioN-prep` (el último es `reinicio12-prep`). Hoy es uno solo: `sudo tools/tanda_final.sh instalar build/reinicioN-usb && sudo tools/install/b2_usb.sh /Volumes/EFI && sudo tools/vulkan-apps.sh --install`.

**4. Disco interno (B1/B4, en espera: Isaac 17-dic, no por ahora).** `tools/install/xnvg_interno.sh plan DIR` no cambia nada y ya pasa en el Mac. `sudo tools/install/xnvg_interno.sh instalar DIR --confirmo-disco-interno` copia los 4 kexts a `/Library/Extensions` y a la auxKC, instala la guardia de arranque y añade `xnvg=1 xnvgguard=1` al `config.plist` interno. La guardia deja el driver inerte tras dos arranques sin escritorio estable (`-xnvgoff` = un arranque sin driver). Vuelta atrás: `sudo tools/install/xnvg_interno.sh vuelta-atras`. Detalle en [docs/B1-B4-INTERNO.md](docs/B1-B4-INTERNO.md).

**Instalación pieza a pieza** (si hace falta cambiar solo una): `kernel/accel/kext/install_auxkc.sh install build/nvga`, `kernel/nvgfb/mac/aux_nvgfb.sh install build/nvgfb/target/NVGFramebuffer.kext`, `metal/install/nvgmetal_install.sh install build/nvgmetal/install/NVGMetal.bundle` y, en el USB, `kernel/k1/k1_usb.sh k1 build/nvgrm --display build/nvgdisplay <punto de montaje>` (comprueba que es un USB externo y no el disco de arranque). Todos van con `sudo`.

**5. Vulkan para apps de terceros** (opcional; no toca NVGMetal ni WindowServer): `sudo tools/vulkan-apps.sh --install`. Instala el ICD de NVIDIA para el loader de Khronos y redirige el MoltenVK que traen las apps (Minecraft, SDL) a ese loader. Afecta a las apps que se abran después. `--status` muestra el estado y `--remove` lo quita.

**6. CUDA para programas nativos** (opcional):
- `tools/cuda-toolkit.sh` descarga cudart, NVRTC y cuBLAS de CUDA 12.9 (wheels oficiales de NVIDIA en PyPI, con SHA-256) junto al driver.
- `native/cuda/build_cuda_dylib.sh` crea `libcuda.dylib` y sus hermanas.
- `tools/cuda-llama.sh deps|build|run` compila y prueba llama.cpp. Las pruebas en la GPU van con el cerrojo `~/xnu-nvg-work/.gpu-lock`.
- `tools/xnvg-cuda setup` lo prepara todo con un comando, y `tools/xnvg-cuda cmake ...` compila un proyecto CUDA cualquiera sin cambiarlo (también `c++`, `env` y `test`). Compilar no necesita la tarjeta ni el driver. Guía: [docs/OTROS-MOTORES.md](docs/OTROS-MOTORES.md). Ejecutar en la GPU lo compilado así está sin validar.

**Después de arrancar:**
- Pruebas (automáticas, dan TODO BIEN o FALLOS): `tools/tanda_final.sh pruebas`. Con lo largo y lo manual (k1_diario): `pruebas --larga`.
- Píxeles de apps reales: `tools/tanda_final.sh apps`.
- Estado: `ioreg -rxw0 -c XnuNvgRM | grep xnvg-`.
- Recogida: `tools/k1_collect.sh 45`.

**Boot-args** (los pone el perfil K1 del USB; con B2, `b2_usb.sh` quita los de AMFI): `-nvkmsnosmooth ipc_control_port_options=0 -v keepsyms=1 debug=0x100 xnvg=1 xnvgcrumb=1`. Solo `xnvg=1` es imprescindible; los demás son de diagnóstico. Todo lo validado va por defecto:
- BAR1 se coloca por `_CRS` del puente. `xnvgbar1=0x7c00000000` lo fuerza a mano.
- Van por defecto el sueño y el despertar, el PAT write-combining, el copy engine, la gamma, la lectura de la capacidad HDR del monitor, la rotación y ASPM L1.
- Con `xnvg=1` se encienden NVGA, NVGAccelerator y NVGFB.

Interruptores (`=0` apaga): `xnvgpm`, `nvgpatwc`, `nvgace`, `nvgfbgamma`, `nvgfbxform`, `nvgaspm`, `nvga`, `nvgaccel`, `nvgfb`, `nvgfbearly`, `nvgahold` y `nvgadesk`. En NVG-MTL, los opt-in (apagados) son `NVG_PAGEABLE` y `NVG_VRAM_GATE`. Por defecto (`=0` apaga): `NVG_TEXEL_BUFFER`, `NVG_DONE_SPIN_US`, `NVG_TESSELLATION`, `NVG_MESH` y `NVG_RECOVER` (los dos últimos en las apps; WindowServer los toma con `=1`). La salida HDR (`nvgfbhdr=1`) y HiDPI (`nvgfbhidpi=1`) van apagadas.

## 5. Pruebas

- **CI de host** (`.github/workflows/host-tests.yml`, Linux, sin GPU): ABI y runtime, `nvg-core` de NVGMetal, NVGA (núcleo, RM, vtables), NVGFB contra las cabeceras KAPI, `ukc` con ASan/UBSan, UVM y conformidad de la capa XNU contra el RM real como Mach-O. En local: `bash kernel/accel/host/run_host.sh`, `bash kernel/nvgfb/host/run_host_tests.sh <ogkm> <out>`, `sh metal/core/test_core.sh`, `bash tools/build-independent.sh test`.
- **Virtual Lab** ([docs/VIRTUAL-LAB.md](docs/VIRTUAL-LAB.md), `.github/workflows/virtual-lab.yml`): simulaciones host-side etiquetadas `SIMULATED` para ciclo RM/GSP, presupuesto VRAM, UVM sintético, fences y diez rutas de fallo. No accede a hardware y nunca cuenta como prueba K1.
- **En la tarjeta** (solo K1): `tools/tanda_final.sh pruebas` (`tools/tanda/NN-*.sh`, una línea `CHECK PASS|FAIL|SKIP` por función en `k1-results/tanda-<fecha>/checks.txt`), `tools/k1_metaltest.sh` (MetalTest), `tools/k1_oracles.sh` (oráculos de layouts y teselación, atómicos), runners de `tools/cuinit/`, `kernel/k1/`. Los resultados quedan en [k1-results/](k1-results).
- **Píxeles de apps reales** (en el Mac, con el cerrojo `~/xnu-nvg-work/.gpu-lock`): `tools/pixeles/apps_pixeles.sh [escenas]` deja `k1-results/pixeles-<fecha>/checks.txt` ([tools/pixeles/README.md](tools/pixeles/README.md)). Test de host: `sh tools/pixeles/test_pixeles.sh`.
- **Medición** (`tools/medicion`, [README](tools/medicion/README.md)): `nvg-gpu` lee el NVML de NVIDIA (potencia, relojes, temperatura), y hay herramientas de FPS, pipelines, eventos, VT, GL y VRAM con llama.cpp. Se compilan con `tools/medicion/compilar.sh`.
- **Shaders rechazados en apps**: `tools/refused_shaders.sh recoger` (Mac) y `tools/refused_shaders.sh repetir <air2nvvm> <dir>` (nube).
- Cada resultado dice si es compilación, prueba de host o ejecución en hardware; las cifras de paridad son estimaciones, no validación.

## 6. Mapa del repositorio

| ruta | qué |
|---|---|
| `kernel/xnu`, `kernel/k0c`, `kernel/k1`, `kernel/uvm` | NVG-RMP: capa XNU, RM como Mach-O, kext K1 y su escalera física, `ukc` + UVM |
| `kernel/display`, `kernel/nvgfb`, `kernel/accel` | NVG-DSP, NVG-FBR, NVG-ACC |
| `kernel/audio`, `kernel/gpusel` | audio HDMI/DP y selección de GPU |
| `metal/` | NVG-MTL: `core/` (nvg-core), `frontal/` (Objective-C), `shader/`, `install/`, `video/`, `docs/` (diseño: empezar por `docs/00-INDICE.md`) |
| `shader/nvvm_graphics/` | NVG-AIR (air2nvvm), GLVC, S3, sondas y oráculos `pb*` |
| `native/`, `include/` | runtime ELF/glibc (`libnvg_abi`), backend RM (`vfd.c`), transporte `rmt_xnvg.c`, contratos NGI/RMT |
| `gl/` | NVGGL: el OpenGL propietario de NVIDIA servido a las apps (`gl/gld/nvggl`); Zink queda como histórico |
| `native/cuda` | `libcuda.dylib` y hermanas, árbol de toolkit para clang `-x cuda` |
| `site/` | web del proyecto (GitHub Pages) |
| `tools/` | build independiente, recogida y pruebas de K1, limpieza de ramas |
| `virtual_lab/` | simulador host-side de contratos PCI/RM/GSP/UVM, VRAM sintética e inyección de fallos (solo SIMULATED) |
| `k1-results/` | datos de los arranques K1 |
| `docs/` | documentación vigente; `docs/historico/` = stages y planes superados (índice en [docs/INDICE.md](docs/INDICE.md)) |

## 7. Documentación

[docs/INDICE.md](docs/INDICE.md) clasifica toda la documentación. Lo esencial:
- Instalar, arrancar, probar y volver atrás: [docs/K1-PLAN.md](docs/K1-PLAN.md).
- Compilar desde un macOS limpio: [docs/BUILD-INDEPENDIENTE.md](docs/BUILD-INDEPENDIENTE.md).
- Lista única de lo que falta: [docs/AUDITORIA-REFERENCIA.md](docs/AUDITORIA-REFERENCIA.md).
- Historial del driver de referencia, en sala limpia: [docs/COMPORTAMIENTOS-REFERENCIA.md](docs/COMPORTAMIENTOS-REFERENCIA.md).
- Disco interno, AMFI y recuperación tras Xid: [docs/B1-B4-INTERNO.md](docs/B1-B4-INTERNO.md), [docs/B2-AMFI.md](docs/B2-AMFI.md) y [docs/B5-RECONSTRUIR.md](docs/B5-RECONSTRUIR.md).
- CUDA: [docs/CUDA-UVM.md](docs/CUDA-UVM.md).
- Norma de adaptar sin reimplementar: [docs/ADAPTADORES.md](docs/ADAPTADORES.md).

Lo superado está en [docs/historico/](docs/historico/README.md).

## 8. Reglas del proyecto

- Nunca simular GPU, RM, fences ni extensiones; nunca quitar validaciones; nunca anunciar capacidades que no existen.
- No parchear bibliotecas de NVIDIA ni modificar WindowServer. NVKMS, RM y UVM se toman sin modificar del tag seleccionado; el objetivo de build es 620.85.02 y 620.70.06 queda como baseline anterior.
- Nada operativo sin validación física; lo experimental, tras un selector y apagado por defecto.
- El repositorio no contiene bibliotecas ni firmware de NVIDIA: el runfile 620.85.02 se descarga y extrae en local (`prepare_driver.py`, SHA-256 fijado) y el código abierto de NVIDIA (MIT) se obtiene del tag y commit fijados. **El paquete sí los contiene**: `NVGMetal.bundle` lleva las bibliotecas de usuario de NVIDIA sin modificar (con firma B2, además, gemelos `.nvgx` con los mismos bytes envueltos en Mach-O) y `firmware/` el GSP. No debe publicarse hasta resolver esa redistribución.
- Las métricas K1 de 620.70.06 no se atribuyen a 620.85.02.
- Licencias: el repositorio aún no tiene `LICENSE` en la raíz (pendiente de decidir), así que solo vale lo que declara cada cabecera SPDX o `LICENSE` de carpeta. Nuestro código es Apache-2.0 (o la que diga su cabecera SPDX). El driver de referencia pasa a GPL-3.0-only desde la versión siguiente a la 3.4.1, así que de esas versiones se puede copiar código: el archivo copiado conserva su aviso de copyright y su SPDX `GPL-3.0-only`, y lo que se distribuya con él queda bajo GPL-3.0. Hasta la 3.4.1 (PolyForm-NC) es solo guía. Lo que ya tengamos escrito en otro lenguaje se continúa.
