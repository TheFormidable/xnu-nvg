# xnu-nvg

Pila de controladores NVIDIA **propios de XNU** para macOS x86_64 (OpenCore) sobre una RTX 5050 (Blackwell, GB207).
Corre el driver **propietario NVIDIA 620.70.06** sin modificarlo (RM, NVKMS, UVM, ICD Vulkan y compilador) y le pone encima
solo **adaptadores** a XNU: nuestro código no reimplementa lo que NVIDIA ya ofrece ([docs/ADAPTADORES.md](docs/ADAPTADORES.md)).
Sin Mesa NVK/NAK y sin la referencia en producción. Objetivo: escritorio acelerado y juegos Metal con el driver propietario.

Rama de trabajo: **`claude/nvga-24H241`** (macOS Sequoia 15.8.3, build 24H241). Hardware de referencia: Ryzen 5 5500, RTX 5050, monitor MSI MP242L.

## 1. Estado (17-dic-2026)

**Arranque K1 desde el USB (17-dic, `reinicio2-usb`; datos en `k1-results/reinicio2-post-20261217-113136` y `k1-results/b6-g1-20261217`):**
- Sin pánico en todo el arranque (la valla de la ISR de NVGRM, 8da6b47, cierra el pánico del 15-dic). Cargados NVGRM y NVGDisplay 620.70.06, NVGAccelerator 0.6.43 y NVGFramebuffer 0.1.11; WindowServer compone con NVGMetal (bundle firmado con la CA de B2) e importa las IOSurface por NVGA.
- Tanda de pruebas (`tools/tanda/NN-*.sh`): **65 PASS, 4 FAIL, 13 SKIP**. FAIL: gamma sin commits (nada cambió la LUT), captura de pantalla casi vacía, 1 Xid 109 que era de la sonda `recover_probe` de otro hilo, y 13 rechazos de `IMPORT_OBJECT_FROM_FD` (0x3d06) en WindowServer.
- **Filas de 128 B** (causa 2 de la auditoría del 17-dic): NVGA 0.6.43 da VRAM con las filas que pide el driver a las IOSurface de 64 B por fila, y NVGMetal las usa por la ruta directa (P1) en vez de la copia P3. `37-acc-pitch` PASS: 0 texturas de WindowServer por P3 a causa del pitch (475 el 12-dic). NVGA 0.6.44 añade el registro de por qué se rechaza un plano (va en el próximo arranque).
- **B6**: `loginwindow` (root) abre NVGMetal. Root solo puede usar el driver si el proceso es de plataforma de Apple, con firma válida y en `/System` o `/usr` (`native/nvg_root.h`); los demás procesos root siguen rechazados.
- **B5**: `recover_probe --fault` PASS en la GPU. Tras un Xid real, NVGMetal rehace el VkDevice con las mismas direcciones GPU y de CPU y los mismos bytes, y WindowServer sigue vivo. Es opt-in (`NVG_RECOVER=1`), [docs/B5-RECONSTRUIR.md](docs/B5-RECONSTRUIR.md).
- La app de Claude se ve completa (fila C2, resuelta).

**Entrega de usuario `final13` (17-dic, sin reinicio):** NVGMetal, NVGGL, NVGGL.loader y NVGVideoDecoder firmados con B2. Tanda de usuario **52 PASS, 0 FAIL, 3 SKIP** (`k1-results/final13-20261217-123216`). Se instala con `sudo tools/tanda_final.sh instalar build/final13`; sin kexts en la carpeta no pide reiniciar, basta con volver a abrir las apps.

**Preparado, pendiente de arranque:**
- **B2, AMFI encendido** (`k1-results/reinicio3-prep`): segundo arranque desde el USB con AMFIAnchor y sin `amfi_get_out_of_my_way`. Cada ELF de NVIDIA va con un gemelo Mach-O firmado ([docs/B2-AMFI.md](docs/B2-AMFI.md)).
- **B1/B4, disco interno con guardia de arranque**: el `plan` pasa en el Mac. Se instala solo con el OK de Isaac y después de que el USB arranque bien ([docs/B1-B4-INTERNO.md](docs/B1-B4-INTERNO.md)).

**Herramientas nuevas (17-dic):**
- `tools/pixeles`: abre apps reales (Vista Previa, Firefox, QuickTime, TextEdit, Ajedrez, Calculadora, Ajustes, Angry Birds) y juzga lo que se ve en pantalla con la captura del sistema. Última pasada con todas las escenas (`pixeles-20261217-114657`): Firefox (CSS, canvas, WebGL, vídeo), QuickTime H.264/HEVC, TextEdit, Ajedrez, Calculadora y Ajustes PASS. Vista Previa PASS después, en `pixeles-20261217-121209`.
- **Captura de shaders rechazados**: cada etapa que air2nvvm o el compilador rechaza en una app se guarda (`.air` + `.job`). `tools/refused_shaders.sh recoger` la junta en el Mac y `repetir` la traduce en la nube. En uso real (17-dic) salieron 44 etapas (`k1-results/vissum-20261215/real-17dic`). Los arreglos de clip distances y function constants ya están en la rama.

**Lo que falta:** la lista única está en [docs/AUDITORIA-REFERENCIA.md](docs/AUDITORIA-REFERENCIA.md). El estado del 13 al 15-dic está en [docs/historico/ESTADO-13-15DIC.md](docs/historico/ESTADO-13-15DIC.md).

**Límites conocidos:**
- El driver exige filas de 128 B en imágenes lineales. Lo cubre NVGA 0.6.43; quedan superficies por P3 por otras causas.
- PCIe va a x8 8 GT/s y el puerto no admite ASPM L1.
- Safari no tiene GPU: su sandbox no deja mapear código de `/Library/GPUBundles`.
- RT (15/16) está en pausa y no se anuncia. `raster_order_group` sigue fallando. MetalFX/DLSS y CUDA no son prioridad.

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

El script pone Lilu → AMFIAnchor → AnchorInjector, desactiva AMFIPass y quita `amfi_get_out_of_my_way` y `amfi=` de los boot-args. Deja `config.plist.antes-b2` como vuelta atrás. El comando exacto del próximo arranque está en `k1-results/reinicio3-prep/LEEME.md`.

**4. Disco interno (B1/B4, pendiente del OK de Isaac).** `tools/install/xnvg_interno.sh plan DIR` no cambia nada y ya pasa en el Mac. `sudo tools/install/xnvg_interno.sh instalar DIR --confirmo-disco-interno` copia los 4 kexts a `/Library/Extensions` y a la auxKC, instala la guardia de arranque y añade `xnvg=1 xnvgguard=1` al `config.plist` interno. La guardia deja el driver inerte tras dos arranques sin escritorio estable (`-xnvgoff` = un arranque sin driver). Vuelta atrás: `sudo tools/install/xnvg_interno.sh vuelta-atras`. Detalle en [docs/B1-B4-INTERNO.md](docs/B1-B4-INTERNO.md).

**Instalación pieza a pieza** (si hace falta cambiar solo una): `kernel/accel/kext/install_auxkc.sh install build/nvga`, `kernel/nvgfb/mac/aux_nvgfb.sh install build/nvgfb/target/NVGFramebuffer.kext`, `metal/install/nvgmetal_install.sh install build/nvgmetal/install/NVGMetal.bundle` y, en el USB, `kernel/k1/k1_usb.sh k1 build/nvgrm --display build/nvgdisplay <punto de montaje>` (comprueba que es un USB externo y no el disco de arranque). Todos van con `sudo`.

**Después de arrancar:**
- Pruebas: `tools/tanda_final.sh pruebas` (k1_diario + `tools/tanda/NN-*.sh`).
- Píxeles de apps reales: `tools/tanda_final.sh apps`.
- Estado: `ioreg -rxw0 -c XnuNvgRM | grep xnvg-`.
- Recogida: `tools/k1_collect.sh 45`.

**Boot-args mínimos** (el perfil K1 los pone): `-v xnvg=1`. Habituales para diagnosticar: `keepsyms=1 debug=0x100 xnvgcrumb=1`. BAR1: sin `xnvgbar1`, NVG-RMP lo coloca por `_CRS` del puente (validado en GPU el 15-dic); `xnvgbar1=0x7c00000000` lo fuerza a mano (la vuelta atrás). Sueño/despertar va por defecto desde el 14-dic (`xnvgpm=0` lo apaga). Con `xnvg=1` ya se encienden NVGA, NVGAccelerator y NVGFB, y `nvgfbearly`, `nvgahold` y `nvgadesk` son el comportamiento por defecto.
Interruptores de emergencia (`=0` apaga): `nvga`, `nvgaccel`, `nvgfb`, `nvgfbearly`, `nvgahold`, `nvgadesk`. Interruptor de emergencia añadido el 12-dic: `nvgpatwc=0` (el PAT write-combining de BAR1 va por defecto). Opt-in (apagados): `nvgfbgamma`, `nvgace` (copy engine para page-off) y, en NVG-MTL, `NVG_PAGER`, `NVG_PAGEABLE`, `NVG_VRAM_GATE`. Por defecto desde el K1 del 12-dic (`=0` apaga): `NVG_TEXEL_BUFFER`, `NVG_DONE_SPIN_US` (100 µs de giro al completar command buffers) y `NVG_TESSELLATION` (en las apps; WindowServer y las cuentas de sistema siguen con el layout fijo).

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

[docs/INDICE.md](docs/INDICE.md) clasifica toda la documentación. Lo esencial: [docs/K1-PLAN.md](docs/K1-PLAN.md) (instalar, arrancar, probar, volver atrás), [docs/AUDITORIA-REFERENCIA.md](docs/AUDITORIA-REFERENCIA.md) (lista única de lo que falta), [docs/B1-B4-INTERNO.md](docs/B1-B4-INTERNO.md), [docs/B2-AMFI.md](docs/B2-AMFI.md) y [docs/B5-RECONSTRUIR.md](docs/B5-RECONSTRUIR.md) (disco interno, AMFI, recuperación tras Xid), [docs/PARIDAD-PORCENTAJE.md](docs/PARIDAD-PORCENTAJE.md) (% por kext), [docs/PENDIENTES.md](docs/PENDIENTES.md) (inventario del 14-dic, superado), [docs/PARIDAD-REFERENCIA.md](docs/PARIDAD-REFERENCIA.md) (comparación funcional con el driver de referencia), [docs/ADAPTADORES.md](docs/ADAPTADORES.md) (norma adaptar-no-reimplementar), [docs/RAMAS-INTEGRADAS.md](docs/RAMAS-INTEGRADAS.md) (qué se integró de cada rama).

## 8. Reglas del proyecto

- Nunca simular GPU, RM, fences ni extensiones; nunca quitar validaciones; nunca anunciar capacidades que no existen.
- No parchear bibliotecas de NVIDIA ni modificar WindowServer. NVKMS y el RM 620.70.06 van sin modificar; nuestra capa es solo XNU.
- Nada operativo sin validación física; lo experimental, tras un selector y apagado por defecto.
- No se distribuye ningún binario de NVIDIA. El paquete 620.70.06 se descarga y extrae en local (`prepare_driver.py`, SHA-256 fijado); el código abierto de NVIDIA (MIT) se clona en la etiqueta 620.70.06.
- Licencia preferida Apache-2.0; no se copia código GPL. El driver de referencia es solo guía de comportamiento, salvo lo escrito por nosotros.
