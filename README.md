# xnu-nvg

Pila independiente de controladores NVIDIA para macOS Intel (x86_64, OpenCore) sobre una RTX 5050 (Blackwell, GB207).
La integración de RM, NVKMS y UVM, NVGDisplay, NVGFramebuffer, NVGAccelerator, NVGMetal y el runtime se reconstruyen
dentro de `xnu-nvg`, usando las bibliotecas oficiales NVIDIA y AIR → NVVM. La producción no depende de NullMoth y no
incluye Mesa NVK ni NAK.

**Estado de `main`: [docs/ESTADO-MAIN.md](docs/ESTADO-MAIN.md).** Plan para ver el escritorio acelerado en el monitor: [docs/PLAN-ESCRITORIO.md](docs/PLAN-ESCRITORIO.md). Ese documento dice qué está aquí, qué se validó en
la tarjeta, cómo se activa cada pieza y qué quedó fuera y por qué. El historial de stages 0.1–144 está en
[docs/HISTORIAL-STAGES.md](docs/HISTORIAL-STAGES.md).

La comparación funcional, medida contra `TheFormidable/nvidia-macos-driver` rama `fable`, está en
[docs/PARIDAD-FABLE.md](docs/PARIDAD-FABLE.md). Distingue código, pruebas de host y evidencia en hardware.

## Etapa 1: independencia del código

La rama de trabajo `chatgpt/independence-stage1` elimina las dependencias operativas del fork antes de compilar o probar. Véase [docs/INDEPENDENCIA-ETAPAS.md](docs/INDEPENDENCIA-ETAPAS.md). Los resultados siguientes son históricos, no validación de esta rama.

## Etapa 2: entorno y compilación

Preparación reproducible y compilación CPU-only en Intel macOS:

```sh
bash tools/build-independent.sh all --install-tools
```

Desde un Mac limpio, instala primero las Apple Command Line Tools con `xcode-select --install`, clona esta rama y ejecuta ese comando. En Intel, instala MacPorts para tu versión de macOS antes de ejecutar el bootstrap; el script prepara las herramientas restantes mediante MacPorts. Detalles: [docs/BUILD-INDEPENDIENTE.md](docs/BUILD-INDEPENDIENTE.md).

El flujo descarga/pinea OGKM 620.70.06 y Vulkan-Headers v1.4.370, prepara las bibliotecas NVIDIA verificadas y compila
NVGRM+NVGUVM, NVGDisplay, NVGFramebuffer, NVGAccelerator, NVGAControl, Vulkan propietario, AIR → NVVM y NVGMetal. No ejecuta pruebas,
no carga ni instala kexts y no modifica EFI/USB. Detalles: [docs/BUILD-INDEPENDIENTE.md](docs/BUILD-INDEPENDIENTE.md).

## Estado y evidencia

Las mediciones físicas documentadas en stages anteriores pertenecen a una configuración previa y no prueban esta
reconstrucción independiente. En esta rama, el código y los scripts se revisan por etapas; cada resultado nuevo debe
identificar si es una prueba de host, una compilación, o una ejecución sobre hardware real. El plan y los bloqueos
actuales están en [docs/INDEPENDENCIA-ETAPAS.md](docs/INDEPENDENCIA-ETAPAS.md), y la medición de dependencia por kext en [docs/INDEPENDENCIA-KEXT.md](docs/INDEPENDENCIA-KEXT.md). El trabajo no se declara operativo
hasta volver a validarlo con la configuración independiente en K1.

Última medición local (2026-12-10): build independiente completo PASS; K1 `prepare` PASS (herramientas de usuario,
sin escritura EFI/USB). En host Darwin: NVGFramebuffer 452/452; NVGA RM 128/128, CE 3405/3405, VA 34/34 y perf 114/114;
núcleo NVGAccelerator 247/247 y suite completa de acelerador PASS; Metal core 3195 checks PASS. La suite de Metal omite las pruebas que dependen
del loader Vulkan ausente. Los harnesses XNU/UKC de Linux no compilan en Darwin (`sched_getcpu`/`gettid`), y el
harness host de NVGDisplay usa ensamblador GNU no aceptado por Apple clang. Ninguno de estos resultados es una
prueba de GPU física. La máquina sigue en su arranque legado; K1 requiere firmware local y validación física con
la configuración independiente. No se instaló/cargó ningún kext ni se modificó EFI/USB o el arranque.

## Estructura

| ruta | qué |
|---|---|
| `native/` | runtime ELF/glibc (`libnvg_abi`), backend RM (`vfd.c`) y transporte de producción únicamente a NVGRM (`rmt_xnvg.c`) |
| `metal/` | NVGMetal: contrato, núcleo `metal/core` (reglas, sparse), capacidades, diseño ASTC/sparse/tile |
| `research/nvvm_graphics/` | air2nvvm y libair2nvvm (AIR → NVVM), GLVC, S3/pipeline binaries, sondas pb* |
| `kernel/xnu`, `kernel/k0c`, `kernel/k1` | NVGRM: capa XNU del RM, RM como Mach-O, kext K1 y la escalera física |
| `kernel/display` | NVGDisplay (NVKMS oficial sobre XNU) |
| `kernel/nvgfb` | NVGFramebuffer |
| `kernel/accel` | NVGAccelerator (A0–A3a) |
| `kernel/uvm` | ukc (capa Linux propia, Apache-2.0) y nvidia-uvm dentro de NVGRM |
| `s145/`, `s146/`, `s148/` | runners de MetalTest, CUDA/UVM, NGX, latencia de fences |
| `docs/` | ABI, stages y estado |

## Pruebas

Las pruebas de host corren en la CI (`.github/workflows/host-tests.yml`) en Linux, sin GPU: pruebas Python, runtime
ABI, núcleo de NVGMetal, NVGA (núcleo, RM y vtables), NVGFB contra las cabeceras KAPI oficiales, ukc con ASan/UBSan,
la puerta de enlace de nvidia-uvm y la conformidad de la capa XNU contra el RM real como Mach-O. Lo que necesita la
tarjeta se valida en el Mac con los runners de `s145/`, `s148/` y `kernel/k1/` y queda anotado en los documentos de
cada componente.

## Reglas del proyecto

- Nunca simular GPU, RM, fences ni extensiones; nunca quitar validaciones; nunca anunciar capacidades que no existen.
- No parchear librerías de NVIDIA ni modificar WindowServer.
- Nada se da por operativo sin validación física; lo experimental va detrás de un selector y apagado por defecto.
- No se distribuye ningún binario de NVIDIA ni ninguno que enlace código de NVIDIA. El paquete 620.70.06 se descarga
  y se extrae localmente (`prepare_driver.py`); el código abierto de NVIDIA (open-gpu-kernel-modules, MIT) se clona
  en la etiqueta 620.70.06 cuando hace falta.
- Preferencia de licencia Apache-2.0; no se copia código GPL.
