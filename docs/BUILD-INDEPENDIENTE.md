# Entorno y compilación independiente

## Objetivo

Preparar y compilar la rama independiente de xnu-nvg en macOS Intel x86_64. El flujo cubre NVGRM, NVGUVM, NVGDisplay,
NVGFramebuffer, NVGAccelerator, NVGAControl, el runtime Vulkan propietario, AIR → NVVM y NVGMetal.

El script no instala kexts, no carga controladores, no cambia OpenCore, no escribe en EFI/USB y no ejecuta pruebas
de host ni pruebas GPU. Las comprobaciones de símbolos, dependencias y firmas que forman parte de los propios
constructores de kext se conservan.

## Requisitos

- macOS Intel x86_64 y SDK de macOS 26 o posterior.
- Xcode o Command Line Tools seleccionados con xcode-select.
- Python 3.9+, Git, curl, xz, zstd y herramientas estándar de Apple.
- LLVM 18+ con llvm-config, llvm-as y llvm-readelf; LLVM 20 es la versión recomendada.
- Espacio libre para el árbol OGKM, las bibliotecas ELF de NVIDIA y los artefactos de compilación.

El proyecto fija las dependencias externas:

| Dependencia | Origen | Pin |
|---|---|---|
| NVIDIA open-gpu-kernel-modules | NVIDIA oficial | 620.70.06 |
| Vulkan-Headers | Khronos oficial | v1.4.370 |
| Bibliotecas NVIDIA user-space | Archivo oficial NVIDIA, extraído sin ejecutar su instalador | 620.70.06 y SHA-256 verificado por prepare_driver.py |
| LLVM | MacPorts o Homebrew | 18+; preferido 20 |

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

Si faltan LLVM, xz o zstd y se desea que el script los instale mediante el gestor de paquetes disponible:

```sh
bash tools/build-independent.sh all --install-tools
```

La instalación de herramientas es opcional y explícita. El script nunca usa sudo para instalar el proyecto ni sus kexts; la opción de herramientas puede invocar MacPorts con sudo para sus paquetes.

## Dependencias y rutas

Por defecto se crean bajo `vendor-local/`:

- `ogkm620/`: checkout limpio del tag NVIDIA 620.70.06.
- `Vulkan-Headers/`: checkout limpio de Khronos v1.4.370.
- `620.70.06/`: bibliotecas ELF extraídas de NVIDIA-Linux-x86_64-620.70.06.run.

Si el archivo NVIDIA no está en `~/Downloads`, establecer `NVG_DRIVER_ARCHIVE`. El script lo descarga si hace falta y verifica el SHA-256 fijado en `prepare_driver.py`. Nunca ejecuta el archivo .run.

Variables opcionales:

- `NVG_OGKM_TREE`: checkout externo del OGKM 620.70.06.
- `NVG_VENDOR_ROOT`: raíz alternativa para dependencias locales.
- `NVG_DRIVER_DIR`: directorio de bibliotecas, debe terminar en `/620.70.06`.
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
