# macOS 27 con Anathema

Estudio del 1-ene-2027. **Nada de esto se ha arrancado**: son comprobaciones sobre los archivos de Apple y lectura de código.

[Anathema](https://github.com/summythq/anathema) (MIT, versión 0.1.5) arranca en un PC el núcleo Intel que Apple todavía incluye en macOS 27.3, con su propio cargador UEFI y sin OpenCore. Los programas que Apple solo publica para sus chips los traduce al instalar; las bibliotecas del sistema, Metal incluida, son las x86_64 de Apple. Por eso nuestro driver puede seguir siendo x86_64 nativo. Es una beta, con la seguridad de macOS relajada.

## Lo que ya encaja

Comparado el núcleo de 27.3 (KDK 26C60, el mismo xnu que 26C62) con el de 26.7.3 (KDK 25G342) y con nuestra capa:

| Qué | Resultado |
|---|---|
| Símbolos públicos del núcleo (BSD, IOKit, Libkern, Mach, Unsupported) | no falta ninguno |
| IOAcceleratorFamily2: clases, tamaños, ranuras y campos | iguales |
| Testigos de desplazamientos que exige la guardia de NVGA | 31 de 31 |
| Vtables de IOFramebuffer, IOService, IOUserClient, AGDC y IOAudio | iguales |
| IOPCIDevice, IOPCIBridge | mismas ranuras; en 27 `getWorkLoop` tiene versión propia |
| Símbolos que desaparecen en las familias | 9, internos de IOPCIFamily e IOSurface; los kexts de `cand15.2` no usan ninguno |
| Frameworks privados enlazados | ninguno. NVGMetal hereda de `MTLIOAccelDevice` (clase privada de Metal) y conoce las rutas de `GPUCompiler` y `AppleMetalOpenGLRenderer`: siguen existiendo en 27.3.1 (26C91), la clase con sus 89 métodos |
| Colección base enlazada en seco | con el enlazador de Anathema, el KDK 26C60 y sus raíces de Apple (53 kexts con código, incluidas IOAcceleratorFamily2, IOGraphicsFamily y IOAudioFamily): 9,5 MiB. Con los nuestros, unos 31 de los 64 MiB, sin contar los kexts propios de Anathema. Todas las bibliotecas que declaran nuestros kexts están en 27.3 con versión compatible. Falta enlazar los nuestros de verdad |

El hardware también: Anathema tiene pruebas en un Ryzen 5 5500 con 12 hilos (con otra placa y una GTX 1650), y allí un driver NVIDIA de terceros mostró el escritorio, solo pantalla, en un arranque.

Se repite solo: `kernel/accel/tools/kdk_fetch.sh 26C60 DIR`, `check_witness.py`, `kdk_kpi.py`, y el trabajo `macos27` de `nvga-kext.yml`.

## Lo que cambia

| Hoy (OpenCore) | Con Anathema | Trabajo |
|---|---|---|
| OpenCore inyecta unos kexts y la colección auxiliar lleva el resto | no carga kexts del disco: todo va enlazado en un solo `xkc.bin` | enlazar los nuestros ahí |
| Sin tope práctico de tamaño | la colección se carga en 0x2000000 y el cargador guarda su registro en 0x6000000: 64 MiB para todo | los nuestros ocupan 21,2 MB (XnuNvgRM 18,5) y 21,9 con VoodooHDA; una colección suya con NVClean acababa en 0x44ee040, así que quedarían unos 27 MiB: cabe, por confirmar al enlazar |
| `boot-args` en `config.plist` | `xargs.txt` en la partición EFI | otro escritor en el instalador |
| Vuelta atrás con la USB | `xkc-try.bin` y `xargs-try.txt` valen para un solo arranque; el siguiente vuelve solo | usarlo siempre para probar |
| AMFI real con AMFIAnchor | AMFI sustituido por el suyo, sin Lilu | AMFIAnchor y AnchorInjector fuera (piden Lilu); ver cómo trata los gemelos firmados |
| WindowServer usa nuestra tubería de pantalla | la imagen normal apaga IOPresentment (`fix39`, `fix40`) y dibuja por procesador | imagen sin esos dos parches (su opción `--gpu`) |
| Su controlador NVIDIA no existe | NVClean pide la misma tarjeta con más prioridad (61000 frente a 3000) | dejarlo fuera de la colección |
| Resizable BAR | su cargador reduce BAR1 a 256 MiB | comprobar BAR1 con nuestro RM |
| VoodooHDA | su AnathemaHDA cubre la placa, no HDMI | que no compitan |
| `xnvg` instala en 15 y 26 | rechaza 27 | modo Anathema |

## Lo que no se sabe todavía

- **Metal de 27**: comparado 26.7.5 (25G450) con 27.3.1 (26C91), las dos cachés Intel: 27 añade 28 métodos a los protocolos que NVGMetal cumple ([lista](../metal/docs/spec/macos27-nuevos.txt)). Ninguno debería cerrar una app: la red de `NVGMTLDevice.m` responde cero o nil y lo anota, que para los `supports*` significa «no lo tengo». Por escribir cuando haya un 27 donde probarlo: los tensores de varios planos y la prioridad de las colas de Metal 4. Se repite con `metal_cache.py` y `cruce_cache.py` (`metal/tools/selectores`). Comparar listas no prueba que Metal de 27 acepte el driver: falta arrancarlo.
- **Shaders del sistema de 27**: medidos con air2nvvm en CPU sobre los metallib de 27.3.1 (26C91) y comparados con 26.7.5 (25G450). «Traducida» es que air2nvvm la acepta; no prueba que se vea bien ni que el compilador de NVIDIA la admita.
  - Escritorio (QuartzCore, SkyLight, RenderBox, CoreUI, MediaCoreUI): se traducen todas las funciones de vértices, fragmentos y kernels, incluidas las nuevas del cristal (`glass_*`, `sdf_*`). Tres grupos necesitan algo más que el shader suelto: las 8 `*_custom_fragment` de RenderBox, la función que la app enlaza al crear el pipeline (comprobado con una de prueba); los 13 `tile_*` de QuartzCore, el modo de tile (`--tile`).
  - Los 30 kernels de desenfoque y copia nuevos de QuartzCore (`compute_simd_blur_*`, `narrow_blur_*_compute`, `downsample_*_compute`…), más 3 que ya faltaban en 26, usan imageblocks y escriben un trozo de ellos en una textura: se añadió esa escritura (`src/imageblock.cpp`). `uber_fragment` pasa un puntero a función a otra función: también añadido (`src/tables.cpp`).
  - Compilador de NVIDIA 620.85.02 en CPU (`ws_pipelines.py`): QuartzCore 227 y los 13 de tile sin probar por esta vía, SkyLight 33, CoreImage 60 y RenderBox 70, con las 8 que esperan función enlazada fuera. En la RTX 5050, con macOS 26.7.5 y un bundle sin instalar (1-ene), la sonda `nvgmetal_slice` pasa: el imageblock entero, una región y el segundo miembro, texel a texel, 0 Xid; `nvgmetal_tile`, compute 63/63 y render 322/322 siguen igual. Los shaders de Apple de 27 no se han ejecutado en la GPU.
  - CoreImage: 186 de 186 kernels. Antes de estos arreglos, resto del sistema, muestra de 2794 funciones en 209 bibliotecas: 2601 (93 %). Lo que falta es casi todo de RealityKit, Vista, CinematicFraming y otras que usan imageblocks o inicializadores sin traducir.
- CUDA, Vulkan y OpenGL: su cargador depende de cómo trate AMFI el código mapeado.
- WindowServer, traducido, con nuestro bundle de Metal.

## Orden

1. Sin arrancar: enlazar nuestros kexts con el núcleo de 27.3 y medir la colección; comparar Metal de 26 y 27; compilar los shaders del sistema de 27.
2. Instalar Anathema en un disco aparte y comprobar que llega al escritorio sin nuestro driver.
3. Solo pantalla: XnuNvgRM, NVGDisplay y NVGFramebuffer, con `xkc-try.bin`.
4. NVGAccelerator y NVGMetal: escritorio acelerado.
5. Vulkan, OpenGL, vídeo, CUDA y audio HDMI.
6. Instalador para 27, sin quitar nada a Tahoe ni a Sequoia.

Anathema es una dependencia externa: se usa tal cual o se le proponen cambios; su código no se copia aquí.

## IOPresentment (2-ene-2027, arranque 5)

La imagen normal de Anathema apaga IOPresentment (fix39: `useIOP` y `useIOP_onIG` en
`/Library/Preferences/com.apple.CoreDisplay.plist`; fix40: `CoreDisplay::UseIOPresentment()` devuelve NO en la caché
compartida). Sin él, WindowServer compone en superficies antiguas: con NVGA y NVGMetal cargados, el compositor Metal se
activa pero la pantalla se sigue componiendo por software sobre búferes sin memoria válida, y WindowServer se cae. El
propio Anathema solo da Metal a WindowServer con IOPresentment (`build --gpu`).

- `tools/macos27/iop.sh` (desde Tahoe o Sequoia, con el disco de 27 montado): `sudo sh iop.sh` hace lo que `--gpu`
  sobre un disco ya instalado (los 3 bytes de Apple y el hash de esa página en la firma; quita las dos claves) y guarda
  lo que cambia; `sudo sh iop.sh volver` lo deja como estaba; `sh iop.sh estado` solo lee. Solo 26C62. Prueba:
  `tools/install/test_iop.sh`.
- NVGA 0.6.47: la apertura de un recurso que la familia pasó a memoria del sistema es esa memoria (antes se negaba y
  el bloqueo de CPU devolvía 0); `nvga-aperture` y los bits de `set_id_mode` en `nvga-wsurf` para el siguiente arranque.
- Sin IOPresentment: línea aparte (rama `claude/macos27-sin-iop`).
