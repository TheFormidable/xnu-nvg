# Entorno y compilación independiente

## Objetivo

Preparar y compilar la rama independiente de xnu-nvg en macOS Intel x86_64. El flujo cubre NVGRM, NVGUVM, NVGDisplay,
NVGFramebuffer, NVGAccelerator, NVGAControl, el runtime Vulkan propietario, AIR → NVVM y NVGMetal.

El script no instala kexts, no carga controladores, no cambia OpenCore, no escribe en EFI/USB y no ejecuta pruebas
de host ni pruebas GPU. Las comprobaciones de símbolos, dependencias y firmas que forman parte de los propios
constructores de kext se conservan.

## Requisitos

- macOS Intel x86_64 y SDK de macOS 26 o posterior.
- Apple Command Line Tools (CLT) instaladas y seleccionadas con xcode-select. El script solicita el instalador si faltan, pero debes completar la ventana de Apple y volver a ejecutarlo.
- Git, curl y herramientas estándar de Apple (incluidas en CLT/macOS).
- Python 3.9+, xz, zstd y LLVM 18+ con llvm-config, llvm-as y llvm-readelf. En Intel, `--install-tools` instala lo que falte mediante MacPorts. Instala MacPorts primero si no está presente; Homebrew no se instala automáticamente en esta ruta Intel.
- Espacio libre para el árbol OGKM, las bibliotecas ELF de NVIDIA y los artefactos de compilación.

El proyecto fija las dependencias externas:

| Dependencia | Origen | Pin |
|---|---|---|
| NVIDIA open-gpu-kernel-modules | NVIDIA oficial | 620.85.02 |
| Vulkan-Headers | Khronos oficial | v1.4.370 |
| Bibliotecas NVIDIA user-space | Archivo oficial NVIDIA, extraído sin ejecutar su instalador | 620.85.02 y SHA-256 verificado por prepare_driver.py |
| LLVM | MacPorts o Homebrew | 18+; preferido 20 |

## Primera instalación desde macOS limpio

El único paso manual previo es instalar/aceptar las Apple Command Line Tools, porque Apple entrega el SDK y el compilador de XNU mediante ese paquete:

```sh
xcode-select --install
```

Cuando termine la instalación, clona la rama de trabajo (`claude/nvga-24H241`) y ejecuta el bootstrap completo:

```sh
git clone --branch claude/nvga-24H241 --depth 1 https://github.com/TheFormidable/xnu-nvg.git
cd xnu-nvg
bash tools/build-independent.sh all --install-tools
```

En Intel, instala MacPorts para tu versión de macOS antes de ejecutar el comando. Con `--install-tools`, el script instala las herramientas de compilación mediante MacPorts y descarga el componente Metal Toolchain con `xcodebuild` si falta. Puede solicitar autenticación para MacPorts. No instala ni carga los kext del proyecto.

## Uso

Desde la raíz del checkout:

```sh
bash tools/build-independent.sh setup
bash tools/build-independent.sh build
```

O preparar y compilar en una sola ejecución:

```sh
bash tools/build-independent.sh all
```

La compilación termina siempre en modo compile-only. Para ejecutar la batería segura de pruebas de host, sin cargar
el driver ni enviar trabajo a la GPU:

```sh
bash tools/build-independent.sh test
```

La fase `test` ejecuta la validación dinámica del ABI, la suite de ABI, TLS, RMT, S3 de host, NVML con backend falso,
las rutas de rechazo de NGI y los fixtures AIR → NVVM. Los resultados quedan en
`build/independent/test-summary.txt` y `build/independent/logs/test-*.log`.

Las pruebas contra el ICD real son explícitas y separadas:

```sh
# Carga la fachada y enumera la GPU con un VkInstance; no crea VkDevice.
bash tools/build-independent.sh test --with-real-icd

# Crea VkDevice y envía el fill/readback acotado a la RTX 5050.
bash tools/build-independent.sh test --with-gpu
```

La última opción puede terminar el proceso sin liberar objetos si un envío/fence queda incierto; no se ejecuta por
defecto ni como parte de la compilación.

Si faltan herramientas, el bootstrap explícito es:

```sh
bash tools/build-independent.sh all --install-tools
```

La instalación de herramientas es opcional y explícita. En Intel, instala MacPorts previamente. Con `--install-tools`, el script instala LLVM/xz/zstd/Python mediante MacPorts y descarga Metal Toolchain con `xcodebuild -downloadComponent MetalToolchain` si hace falta. Nunca instala ni carga los kext del proyecto.

## Selección de versión

El valor predeterminado es `NVG_DRIVER_VERSION=620.85.02`. Para reproducir la versión histórica `620.70.06`, establece esa variable explícitamente antes de ejecutar el orquestador. No mezcles OGKM, bibliotecas ELF ni firmware de versiones distintas. El build `.85.02` sigue siendo compile-only hasta pasar validación física en la RTX 5050; las métricas K1 históricas no se atribuyen a esta versión.

## Dependencias y rutas

Por defecto se crean bajo `vendor-local/`:

- `ogkm-620.85.02/`: checkout limpio del tag NVIDIA 620.85.02.
- `Vulkan-Headers/`: checkout limpio de Khronos v1.4.370.
- `620.85.02/`: bibliotecas ELF extraídas de NVIDIA-Linux-x86_64-620.85.02.run.

Si el archivo NVIDIA no está en `~/Downloads`, establecer `NVG_DRIVER_ARCHIVE`. El script lo descarga si hace falta y verifica el SHA-256 fijado en `prepare_driver.py`. Nunca ejecuta el archivo .run.

Variables opcionales:

- `NVG_DRIVER_VERSION`: versión NVIDIA seleccionada; default `620.85.02`.
- `NVG_DRIVER_ARCHIVE`: ruta alternativa al `.run` oficial (SHA-256 verificado).
- `NVG_FIRMWARE_DIR`: firmware extraído y verificado para esa misma versión.
- `NVG_OGKM_TREE`: checkout externo del OGKM 620.85.02.
- `NVG_VENDOR_ROOT`: raíz alternativa para dependencias locales.
- `NVG_DRIVER_DIR`: directorio de bibliotecas, debe terminar en `/620.85.02`.
- `NVG_VULKAN_HEADERS_DIR`: checkout alternativo de Vulkan-Headers.
- `NVG_VULKAN_INCLUDE`: include alternativo explícito; omite el checkout fijado, pero debe contener `VK_KHR_pipeline_binary`.
- `LLVM_CONFIG`: ruta a llvm-config.
- `NVG_BUILD_OUT`: directorio de artefactos y logs.

## Orden de compilación

1. AIR → NVVM: `libair2nvvm.a`, comando y herramienta de enlace.
2. Runtime propietario: ABI, TLS, facade Vulkan, inventarios ELF y manifiestos de la closure.
3. NGI y herramientas de consulta de capacidades.
4. S3 / `VK_KHR_pipeline_binary` compile target.
5. NVGRM junto con NVGUVM/UKC.
6. NVGDisplay, enlazado contra NVGRM.
7. NVGFramebuffer, NVGAccelerator y el kext auxiliar NVGAControl.
8. NVGMetal frontal y, si están presentes los layouts medidos, el bundle autocontenido.

La validación de NVGFramebuffer usa `kmutil libraries -p <bundle> --xml`: el comando debe resolver todos los símbolos una sola vez y cada biblioteca requerida debe figurar en `OSBundleLibraries`. El conteo de `nm -u` es el número de imports del Mach-O, no el número de símbolos sin resolver; no se considera un fallo por sí solo. Si `kmutil` no puede producir la closure o el XML no se puede interpretar, el constructor falla en lugar de marcar el componente como PASS.

## Salidas

- `build/independent/environment.txt`: versiones, commits y pins del entorno.
- `build/independent/build-summary.txt`: resultado por componente.
- `build/independent/logs/`: log individual de cada compilador.
- `build/independent/kernel/`: bundles de kext compilados.
- `build/`: runtime, librerías, manifiestos y herramientas nativas.

Los scripts `tools/k1-30-build.sh` y `tools/k1-32-build.sh` permanecen como entradas de compatibilidad y delegan en este orquestador.

## Separación de fases

El orquestador exporta `NVG_BUILD_ONLY=1`. Los constructores compilan los binarios auxiliares, pero omiten la carga dinámica
del ABI, la ejecución de pruebas NVML/NGI y las traducciones AIR de fixtures. No invoca runners de host ni runners GPU.
Los módulos CUDA/NGX/DLSS opcionales se incorporan solo si están presentes en el paquete local; su ausencia no bloquea la closure Vulkan base.
La fase de pruebas se hará aparte, después de revisar los resultados de compilación.

## Compilar solo un componente (flujo diario en el Mac)

Tras el primer `all`, cada kext se recompila por separado (comandos y rutas de instalación: [K1-PLAN.md](K1-PLAN.md), fase A):
`kernel/k1/build_kext.sh OGKM OUT --uvm` (NVGRM), `kernel/display/build_kext.sh OGKM NVGRM_OUT OUT` (NVGDisplay, necesita la salida de NVGRM),
`kernel/nvgfb/build_kext.sh target OGKM OUT`, `kernel/accel/kext/build_kext.sh OGKM OUT` (NVGA), `kernel/accel/control/build_kext.sh OGKM OUT` (NVGAControl),
`metal/frontal/build_macos.sh OUT` y `metal/install/make_bundle.sh OUT build` (NVGMetal; necesita `build/libair2nvvm.a` y `build/libnvg_vulkan.dylib` del `all`).
Los kexts y el Objective-C no se compilan en la nube; las pruebas de host sí corren en Linux (CI).

## Firma B2 (AMFI encendido)

Para arrancar sin `amfi_get_out_of_my_way` todo lo que carga en un proceso con AMFI activo se firma con la CA propia ([B2-AMFI.md](B2-AMFI.md)):

1. Una vez: `bash tools/make_amfi_anchor.sh --amfianchor <checkout de AMFIAnchor>`. Deja las claves y el llavero en `~/xnu-nvg-signing` (nunca dentro del repo) e imprime la huella de la hoja.
2. Con cada build: `metal/install/nvgmetal_elfsign.sh BUNDLE HUELLA LLAVERO` (gemelos Mach-O del cierre ELF y nueva firma del bundle) y `tools/install/b2_sign_extra.sh DIR HUELLA LLAVERO` (NVGGL, NVGGL.loader, libnvggl_nv, nvggl_publish, libnvg_vulkan y NVGVideoDecoder de la carpeta de la tanda).

## Carpeta de una tanda

`tools/tanda_final.sh instalar DIR` instala lo que encuentre en `DIR`: `nvga/` (salida de NVGA), `nvgfb/NVGFramebuffer.kext`, `nvgmetal/NVGMetal.bundle`, `nvggl/` (NVGGL.bundle y sus dylibs), `vtplugin/NVGVideoDecoder.bundle`, `nvgrm/` y `nvgdisplay/` (al USB K1). Sin kexts no pide reiniciar. Cómo instalar y arrancar: [README](../README.md), sección 4.
