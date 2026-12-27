# XNU-NVIDIA-GRAPHICS (XNU-NVG)

Proyecto independiente, no afiliado, patrocinado ni certificado por NVIDIA Corporation ni Apple Inc.

Pila de controladores NVIDIA **propios de XNU** para macOS x86_64 (OpenCore) sobre una RTX 5050 (Blackwell, GB207).
El build usa **NVIDIA 620.85.02** (RM, NVKMS, UVM, ICD Vulkan y compilador), que arranca y pasa las pruebas en la RTX 5050 desde reinicio15 (21-dic). 620.70.06 queda como base anterior seleccionable.

**No hay ninguna versión publicada todavía**: para instalar hay que compilar (sección 3). El proyecto le pone encima
solo **adaptadores** a XNU: nuestro código no reimplementa lo que NVIDIA ya ofrece ([docs/ADAPTADORES.md](docs/ADAPTADORES.md)).
Sin Mesa NVK/NAK y sin la referencia en producción. Objetivo: escritorio acelerado y juegos Metal con el driver propietario.

Rama de trabajo: **`claude/nvga-24H241`** (macOS Sequoia 15.8.3, build 24H241). Hardware de referencia: Ryzen 5 5500, RTX 5050, monitor MSI MP242L.

## 1. Estado (27-dic-2026)

Historia completa por fecha: [CHANGELOG.md](CHANGELOG.md). Toda cifra de este README es de GPU (medida en la tarjeta) salvo que diga «host», y lleva su versión del driver; una cifra de 620.70.06 no vale para 620.85.02. Migración y límites: [NVIDIA 620.85.02](docs/NVIDIA-620-85.02.md). Web del proyecto: [`site/`](site/index.html) (GitHub Pages desde `main`).

**Arranque actual: `reinicio37`** (instalado con `xnvg instalar`; desde el USB, NVIDIA 620.85.02; `k1-results/reinicio37-post/`).
- **Validado en reinicio37:** 0 Xid; pasan los 9 fallos que la prueba con la VRAM llena daba en reinicio36 (repetición corta); Isaac confirmó cursor, audio HDMI automático, Ajedrez, Mapas, Ajustes, QuickTime, Brave y sonido. Pasada automática sin apps: 96 bien y 2 fallos de la propia prueba, ya corregidos. El fallo de tiempo en la presentación entre dos programas también era de la prueba.
- **Hecho y aún sin instalar:** dos arreglos del cuadro de ruido en Mapas (pasan en la GPU) y una guardia de pantalla contra la congelación (sin probar en la tarjeta).
- **reinicio36:** instalación con el instalador real; tanda 82 PASS, 0 FAIL, 11 SKIP; prueba corta 77/0/11.
- **reinicio35:** tanda sin CUDA 82 PASS, 0 FAIL, 11 SKIP, 0 Xid, sin superficies rechazadas; Smooth Motion activado por defecto en las apps Vulkan (240 enviadas, 480 presentadas); la GPU se recupera de un fallo real en una app (PASS 9/9) y en el escritorio (confirmado a ojo por Isaac). CUDA sin repetir.
- **Fluidez junto al Dock:** confirmada por Isaac en reinicio35. Smooth Motion se nota «un poco» en Minecraft.
- **Recuperación tras un fallo de GPU (Xid): validada** en reinicio35 con fallo provocado, en una app y en el escritorio.
- **Validado en reinicio34:** arranque (0 Xid), reposo, rotación con sus clics, Ajustes → Pantallas y HDR, Minecraft (con Smooth Motion, 540 FPS de juego y unos 1100 presentados en un mundo de prueba), Strata, PolyStrata, Ollama, vídeo H.264/HEVC, Vulkan con el cargador estándar y Brave (WebGL2, WebGPU, H.264/HEVC). WindowServer en reposo, 0,5–2,7 % de CPU.
- **Tanda en reinicio34: 81 PASS, 1 FAIL, 11 SKIP** (sin CUDA); el único FAIL fue con la VRAM llena: el RM negó 4 MiB y WindowServer copió la superficie, que es la vía prevista.
- **Batería completa en reinicio28** (25-dic, `k1-results/reinicio28-bateria/`): tanda 82 PASS, 0 FAIL, 11 SKIP; vídeo H.264/HEVC, Vulkan para apps, apps de Apple, cambio de Hz y apagado de pantalla bien; 0 Xid. Falla Ajustes → Pantallas. No incluye CUDA, dormir ni recuperación. Antes, en reinicio27, 4 rondas seguidas 82/0.
- **Audio HDMI: funciona**, se enciende solo, sigue tras dormir y despertar y vuelve al desconectar y conectar el cable (reinicio27).
- Arranque desde el disco interno: verificado por Isaac (25-dic).
- Dormir y despertar: la GPU despierta bien. El ratón USB puede no volver solo (el controlador USB de la placa, no el driver).
- Pantalla apagada y encendida 3/3, gamma, vídeo H.264/HEVC, convertir a HEVC, MPS Lanczos y 99 → 60 → 99 Hz: bien.
- Driver refactorizado: los ficheros grandes de NVGMetal y NVGA van repartidos y los arranques usan un solo `tools/reinicio.sh`.
- **Encendido:** HDR (`nvgfbhdr=1`) y color a 10 bits. **Apagado:** HiDPI (no testeado: el monitor no lo permite). Los boot-args llevan `revcpu=0` (macOS muestra «Core i5»): el nombre de CPU de RestrictEvents dañaba una página de la caché de macOS y cerraba apps.
- CUDA en reinicio32: tanda 58 PASS, 1 FAIL, 7 SKIP, 0 Xid, con OptiX (`k1-results/cuda-20261225-r32/`).
- Cinco motores generan en la RTX 5050 (25-dic, una corrida cada uno y cada uno con su modelo, así que no se comparan entre sí): llama.cpp 54,6 t/s, Ollama 54,7, Strata 52,8, PolyStrata 43,7 y Basalt 80,1 ([tabla](docs/OTROS-MOTORES.md#los-cinco-motores-de-un-vistazo-25-dic-2026)). Sus paquetes están publicados (*Release* `mac-intel-0.1` de cada fork).
- Con la VRAM casi llena, imágenes y buffers van a memoria del sistema.

**Abierto** (no cuenta como validado):

| Punto | Estado (27-dic) |
|---|---|
| Apps de llama.cpp y Basalt | no abrían en reinicio34; pendientes de repetir |
| No Man's Sky | se juega con MetalFX Spatial, 0 Xid (reinicio27); en «ultra quality» los FPS bajan demasiado. MetalFX Temporal/DLSS no verificado |
| Cuadros negros en Strata | no salen con el rodeo (apagar el dibujo acelerado de WebKit en la app); la causa en el driver sigue abierta |
| CUPTI (perfilado CUDA) | funciona con la 13.0.85 (la que instala `xnvg-cuda setup`): admite la RTX 5050 y entrega los registros de copias de memoria; no validados los demás tipos de actividad, los avisos por llamada ni un perfilador real ([CUDA-UVM](docs/CUDA-UVM.md#cupti-y-la-rtx-5050)) |
| Apagado/detach colgado (R1) y timeouts de GSP (R5) | sin causa ni revisión con registros |
| Gestión de la GPU | `tools/nvg-smi` solo lee; sin control de potencia, relojes ni ventilador, ni app de monitorización |
| Versión instalable | sin `v0.1.0` publicada; el instalador funciona en este Mac, sin probar en un equipo limpio; la prueba del release (`tools/prueba/curioso.sh`, ~12 min) aún no se ha corrido en la tarjeta |
| Congelación de pantalla | ocurrió en reinicio37 (26-dic) durante la prueba del release, sin Xid; causa sin saber |
| Mapas | cuadro de ruido sobre el marcador; arreglado en el código, falta verlo instalado |
| macOS 26.7.5 (25G450) | **no soportado**: arranca con imagen y sin aceleración; adaptación en curso |
| Metal 4 | escrito, apagado por defecto y sin probar en la GPU |

- **Motores con CUDA:** `tools/xnvg-cuda` compila un proyecto CUDA sin cambiarlo ([docs/OTROS-MOTORES.md](docs/OTROS-MOTORES.md)). Comparación de [Basalt, Strata y PolyStrata con el mismo modelo](docs/OTROS-MOTORES.md#basalt-strata-y-polystrata-con-el-mismo-modelo): archivos distintos, calidad sin medir y Basalt experimental. El caso de Basalt, paso a paso: [docs/BASALT.md](docs/BASALT.md).
- **No verificado** (este PC no permite probarlo): HiDPI (no testeado), DLSS en un juego, más de 100 Hz y DSC, VRR, ASPM L1, multimonitor, multi-GPU y otras tarjetas.
- **Todavía sin validar:** reset de canal, detach, borrado de VRAM fuera de CUDA (memoria gestionada, Vulkan y Metal; en CUDA pasa), y DLSS Frame Generation y Ray Reconstruction (incluidos desde reinicio32).
**Qué funciona en la RTX 5050.** Cada línea dice dónde se probó; lo anterior a reinicio26 solo se ha repetido en lo que cubren la tanda y las pruebas de arriba. Un solo monitor (1080p, 99 Hz) y una tarjeta.

| Área | Probado | Dónde |
|---|---|---|
| Escritorio | WindowServer sobre NVG-MTL, AMFI encendido, color a 10 bits, gamma, cambio de Hz, sueño | hasta reinicio20 |
| Metal | compute, render, mesh, tile shading (con MSAA), argument buffers, ICB, teselación, MetalFX, y DLSS SR/DLAA solo en sondas (no verificado en juegos), ray tracing 58/58 en las apps que crean estructuras de aceleración | sondas de reinicio15–24 |
| Apps | Ajedrez, un vídeo, Asphalt 8, Angry Birds, Terminal | reinicio16–18 |
| OpenGL y Vulkan | GL de NVIDIA para las apps; Vulkan propietario y MoltenVK redirigido | tandas hasta reinicio20 |
| Vídeo | decodificación H.264/HEVC igual que por software; H.264 y HEVC en QuickTime | tandas; reinicio26 |
| Audio | sonido por HDMI, encendido automático, tras dormir y tras reconectar | reinicio27 |
| Energía | pantalla apagada/encendida 3/3, dormir y despertar con audio | reinicio26–27 |
| CUDA | tanda completa en reinicio32: 58 PASS, 1 FAIL, 7 SKIP; el FAIL es que el Vulkan 620.85.02 de NVIDIA no ofrece `VK_NV_external_compute_queue`; OptiX, ocho librerías con prueba básica (incluida CUPTI 13.0.85), un proceso no lee la VRAM de otro; `test-backend-ops` 24 832/24 832 (reinicio28) | 620.85.02 |

Minecraft, según lo medido por Isaac (24-dic): unos 145 FPS, máximo 200, con 32 chunks de distancia, 32 de simulación y gráficos al máximo; con 12 y 12, normalmente entre 400 y 800, con picos de 1000. Cifra antigua, medida con 620.70.06 y no repetida: VRAM en reposo 1202 MiB.

**Lo que no está implementado o no se ha validado** se detalla en [docs/PENDIENTES.md](docs/PENDIENTES.md) y, frente al driver de referencia, fila a fila en [docs/AUDITORIA-REFERENCIA.md](docs/AUDITORIA-REFERENCIA.md). Lo principal: multimonitor, DSC, VRR, multi-GPU y HiDPI (no verificados: este PC no permite probarlos); Pantallas con HDR, audio por DisplayPort, RTD3; texturas dispersas, mapas de tasa de rasterización, `presentedTime`, desenfoque de movimiento en ray tracing y Metal 4 (solo macOS 26). Safari solo tiene un extra experimental, sin validar. Frame Generation no se hará.

Durante el arranque la pantalla queda negra, sin la manzana. **Nada se da por operativo sin validación física**.

## 2. Cómo funciona

Nombres cortos (solo al hablar; el código y los bundles conservan los largos):

| alias | componente | qué es | dónde |
|---|---|---|---|
| **NVG-RMP** | `XnuNvgRM.kext` (NVGRM + NVGUVM) | El RM y `nvidia-uvm` oficiales de la versión seleccionada, compilados **sin cambios** como Mach-O de kernel + la capa XNU (`nvxnu_*`, `ukc`: nuestra capa Linux mínima, GPL-3.0-only). El build selecciona 620.85.02; 620.70.06 es la base anterior. Publica `XnuNvgRM` y `XnuNvgRMT` (transporte `xnvg-v1`), carga GSP, redimensiona BAR1 y lee PAT/PCIe | `kernel/xnu`, `kernel/k0c`, `kernel/k1`, `kernel/uvm` |
| **NVG-DSP** | `NVGDisplay.kext` | NVKMS oficial de la versión seleccionada (620.85.02 por defecto; 620.70.06 como base anterior) sin modificar sobre XNU (modos, EDID, flips por la KAPI) | `kernel/display` |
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
| `xnvg ajustes [NOMBRE VALOR]` | ve o cambia ajustes (`fps`, `raytracing`, `recuperacion`, `registro-caidas`) sin editar ficheros; `defecto` los quita |
| `sudo xnvg volver` | vuelve a la versión anterior |
| `sudo xnvg quitar` | quita todo, también ajustes y archivos de NVIDIA (el USB vuelve a su perfil guardado) |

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

El script pone Lilu → AMFIAnchor → AnchorInjector, desactiva AMFIPass y quita `amfi_get_out_of_my_way` y `amfi=` de los boot-args. Deja `config.plist.antes-b2` como vuelta atrás. El comando exacto de cada arranque está en el `LEEME.md` de su carpeta `k1-results/reinicioN-prep` Los arranques actuales se compilan e instalan con `tools/reinicio.sh` (ver su cabecera). El comando pieza a pieza es: `sudo tools/tanda_final.sh instalar build/reinicioN-usb && sudo tools/install/b2_usb.sh /Volumes/EFI && sudo tools/vulkan-apps.sh --install`.

**4. Disco interno (B1/B4, en espera: Isaac 17-dic, no por ahora).** `tools/install/xnvg_interno.sh plan DIR` no cambia nada y ya pasa en el Mac. `sudo tools/install/xnvg_interno.sh instalar DIR --confirmo-disco-interno` copia los 4 kexts a `/Library/Extensions` y a la auxKC, instala la guardia de arranque y añade `xnvg=1 xnvgguard=1` al `config.plist` interno. La guardia deja el driver inerte tras dos arranques sin escritorio estable (`-xnvgoff` = un arranque sin driver). Vuelta atrás: `sudo tools/install/xnvg_interno.sh vuelta-atras`. Detalle en [docs/B1-B4-INTERNO.md](docs/B1-B4-INTERNO.md).

**Instalación pieza a pieza** (si hace falta cambiar solo una): `kernel/accel/kext/install_auxkc.sh install build/nvga`, `kernel/nvgfb/mac/aux_nvgfb.sh install build/nvgfb/target/NVGFramebuffer.kext`, `metal/install/nvgmetal_install.sh install build/nvgmetal/install/NVGMetal.bundle` y, en el USB, `kernel/k1/k1_usb.sh k1 build/nvgrm --display build/nvgdisplay <punto de montaje>` (comprueba que es un USB externo y no el disco de arranque). Todos van con `sudo`.

**5. Vulkan para apps de terceros** (opcional; no toca NVGMetal ni WindowServer): `sudo tools/vulkan-apps.sh --install`. Instala el ICD de NVIDIA para el loader de Khronos y redirige el MoltenVK que traen las apps (Minecraft, SDL) a ese loader. Smooth Motion (un fotograma generado entre cada dos) queda activado para esas apps Vulkan (añade latencia; el escritorio no lo usa); `--smooth off` lo apaga y `NVPRESENT_ENABLE_SMOOTH_MOTION=0` solo en una app. Afecta a las apps que se abran después. `--status` muestra el estado y `--remove` lo quita.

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

Interruptores (`=0` apaga): `xnvgpm`, `nvgpatwc`, `nvgace`, `nvgfbgamma`, `nvgfbxform`, `nvgaspm`, `nvga`, `nvgaccel`, `nvgfb`, `nvgfbearly`, `nvgahold` y `nvgadesk`. En NVG-MTL, los opt-in (apagados) son `NVG_PAGEABLE` y `NVG_VRAM_GATE`. Por defecto (`=0` apaga): `NVG_TEXEL_BUFFER`, `NVG_DONE_SPIN_US`, `NVG_TESSELLATION`, `NVG_RECOVER` y `NVG_MESH` (este último en las apps; WindowServer lo toma con `=1`). La salida HDR (`nvgfbhdr=1`) y HiDPI (`nvgfbhidpi=1`) van apagadas.

## 5. Pruebas

- **CI de host** (`.github/workflows/host-tests.yml`, Linux, sin GPU): ABI y runtime, `nvg-core` de NVGMetal, NVGA (núcleo, RM, vtables), NVGFB contra las cabeceras KAPI, `ukc` con ASan/UBSan, UVM y conformidad de la capa XNU contra el RM real como Mach-O. En local: `bash kernel/accel/host/run_host.sh`, `bash kernel/nvgfb/host/run_host_tests.sh <ogkm> <out>`, `sh metal/core/test_core.sh`, `bash tools/build-independent.sh test`.
- **Virtual Lab** (`.github/workflows/virtual-lab.yml`): simulaciones host-side etiquetadas `SIMULATED` para ciclo RM/GSP, presupuesto VRAM, UVM sintético, fences y diez rutas de fallo. No accede a hardware y nunca cuenta como prueba K1.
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
| `tools/` | build e instalador (`xnvg`), arranques (`reinicio.sh`), tandas, pruebas y CUDA (`xnvg-cuda`) |
| `virtual_lab/` | simulador host-side de contratos PCI/RM/GSP/UVM, VRAM sintética e inyección de fallos (solo SIMULATED) |
| `k1-results/` | datos de los arranques K1 |
| `docs/` | documentación vigente; índice en [docs/INDICE.md](docs/INDICE.md) |

## 7. Documentación

[docs/INDICE.md](docs/INDICE.md) clasifica toda la documentación. Lo esencial:
- **Desde cero:** [docs/INSTALAR.md](docs/INSTALAR.md) (borrador del release). Compilar y mantener: [docs/MANTENER.md](docs/MANTENER.md).
- Instalar, arrancar, probar y volver atrás: [docs/K1-PLAN.md](docs/K1-PLAN.md).
- Compilar desde un macOS limpio: [docs/BUILD-INDEPENDIENTE.md](docs/BUILD-INDEPENDIENTE.md).
- Lista única de lo que falta: [docs/AUDITORIA-REFERENCIA.md](docs/AUDITORIA-REFERENCIA.md).
- Historial del driver de referencia, en sala limpia: [docs/COMPORTAMIENTOS-REFERENCIA.md](docs/COMPORTAMIENTOS-REFERENCIA.md).
- Disco interno, AMFI y recuperación tras Xid: [docs/B1-B4-INTERNO.md](docs/B1-B4-INTERNO.md), [docs/B2-AMFI.md](docs/B2-AMFI.md) y [docs/B5-RECONSTRUIR.md](docs/B5-RECONSTRUIR.md).
- CUDA: [docs/CUDA-UVM.md](docs/CUDA-UVM.md).
- Norma de adaptar sin reimplementar: [docs/ADAPTADORES.md](docs/ADAPTADORES.md).

Lo superado está en el historial de git ([cómo verlo](docs/INDICE.md#histórico)).

## 8. Reglas del proyecto

- Nunca simular GPU, RM, fences ni extensiones; nunca quitar validaciones; nunca anunciar capacidades que no existen.
- No parchear bibliotecas de NVIDIA ni modificar WindowServer. NVKMS, RM y UVM se toman sin modificar del tag seleccionado; el objetivo de build es 620.85.02 y 620.70.06 queda como baseline anterior.
- Nada operativo sin validación física; lo experimental, tras un selector y apagado por defecto.
- El repositorio no contiene bibliotecas ni firmware de NVIDIA: el runfile 620.85.02 se descarga y extrae en local (`prepare_driver.py`, SHA-256 fijado) y el código abierto de NVIDIA (MIT) se obtiene del tag y commit fijados. El paquete tampoco: el instalador los saca en cada Mac del `.run` oficial (`tools/nvidia.sh`).
- Las métricas K1 de 620.70.06 no se atribuyen a 620.85.02.
- Licencia: **GPL-3.0-only** ([LICENSE](LICENSE)). Avisos en [NOTICE](NOTICE), terceros en [THIRD-PARTY.md](THIRD-PARTY.md), marcas en [TRADEMARKS.md](TRADEMARKS.md) y origen del código en [docs/PROCEDENCIA.md](docs/PROCEDENCIA.md). El código copiado conserva su copyright y su SPDX.
