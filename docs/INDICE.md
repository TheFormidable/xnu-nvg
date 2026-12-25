# Índice de documentación (24-dic-2026)

Empezar por el [README](../README.md): estado, cómo funciona la pila, cómo se construye y cómo se instala. Cambios por fecha: [CHANGELOG.md](../CHANGELOG.md). Web: [`site/`](../site/index.html).

## Vigente (docs/)

| documento | para qué |
|---|---|
| [PENDIENTES.md](PENDIENTES.md) | lo que falta, ordenado por lo que lo bloquea |
| [PROXIMO-PAQUETE.md](PROXIMO-PAQUETE.md) | qué entra en el próximo paquete (sin cerrar), plan de vuelta al Mac y comprobaciones de arranque |
| [K1-PLAN.md](K1-PLAN.md) | preparar, instalar, probar y volver atrás en un arranque K1 desde el USB |
| [BUILD-INDEPENDIENTE.md](BUILD-INDEPENDIENTE.md) | entorno de compilación desde un macOS limpio (`tools/build-independent.sh`), pins, firma B2 y carpeta de una tanda |
| [AUDITORIA-REFERENCIA.md](AUDITORIA-REFERENCIA.md) | **lista única de lo que falta** frente al driver de referencia, por kext y componente (R, F, A, M, S, G, U, E, X, T) |
| [COMPORTAMIENTOS-REFERENCIA.md](COMPORTAMIENTOS-REFERENCIA.md) | historial completo (1.x–3.x) del driver de referencia leído en sala limpia: 215 filas C/SEL/AIR con su estado y su sonda |
| [NVIDIA-620-85.02.md](NVIDIA-620-85.02.md) | migración de versión, extracción de firmware y límites de validación. |
| [VIRTUAL-LAB.md](historico/VIRTUAL-LAB.md) | laboratorio host-side determinista: ciclo RM/GSP simulado, VRAM sintética e inyección de fallos; nunca sustituye pruebas K1 |
| [Basalt en macOS Intel](https://github.com/TheFormidable/basalt/tree/macos-intel) | puerto experimental, en su propio repositorio |
| [CUDA-UVM.md](CUDA-UVM.md) | CUDA sobre `/dev/nvidia-uvm`: estado, pruebas, `libcuda.dylib`, compilar CUDA en macOS y llama.cpp |
| [DECISIONES-22DIC.md](historico/DECISIONES-22DIC.md) | Registro de las decisiones tomadas sin Isaac el 22-dic (histórico) |
| [OTROS-MOTORES.md](OTROS-MOTORES.md) | Guía para autores de motores de inferencia: compilar con nuestro CUDA sin cambiar el proyecto (`tools/xnvg-cuda`), cómo se portaron llama.cpp, Ollama, Strata, PolyStrata y Basalt (experimental), y qué está validado |
| [BASALT.md](BASALT.md) | El caso Basalt completo: cómo se adaptó, qué falló, cómo se midió, coma flotante y lo que queda abierto |
| [B1-B4-INTERNO.md](B1-B4-INTERNO.md) | arranque desde el disco interno con guardia de arranque (preparado, no instalado) |
| [B2-AMFI.md](B2-AMFI.md) | AMFI encendido: CA propia con AMFIAnchor y gemelos Mach-O firmados del cierre ELF (en uso desde reinicio3) |
| [B5-RECONSTRUIR.md](B5-RECONSTRUIR.md) | rehacer el dispositivo NVGMetal tras un Xid (`NVG_RECOVER`, por defecto en las apps) |
| [A1-pageoff-sin-cerrojo.md](A1-pageoff-sin-cerrojo.md) | diseño del page-off de NVGA sin el cerrojo de la familia (fila A1) |
| [WEBGL.md](historico/WEBGL.md) | WebGL en navegadores (VSBM): causas y arreglos |
| [ADAPTADORES.md](ADAPTADORES.md) | norma «adaptar, no reimplementar» y qué piezas la incumplen |
| [REFACTOR.md](REFACTOR.md) | plan y reglas de la refactorización en curso |
| [INTERRUPTORES.md](INTERRUPTORES.md) | tabla generada de las variables `NVG_*` |
| [NOTAS-v0.1.0.md](NOTAS-v0.1.0.md) | borrador de notas de la versión previa (sin publicar) |
| [PC3-PRESENTAR-SIN-BLIT.md](PC3-PRESENTAR-SIN-BLIT.md) | OpenGL sin el blit de Apple (`NVGGL_LAYER=1`, sin validar) |
| [B5-PRUEBA-ESCRITORIO.md](B5-PRUEBA-ESCRITORIO.md) | cómo probar la recuperación en WindowServer (sin ejecutar) |
| [RAMAS-BORRADAS.md](historico/RAMAS-BORRADAS.md) | ramas borradas con su SHA |

Los documentos de diseño de `kernel/*/docs` y `metal/docs` llevan arriba una nota con lo que ya no vale.

## Por componente

| componente | documentos |
|---|---|
| NVG-RMP (NVGRM, UVM) | `kernel/docs/` (`K-UVM-nvgrm.md`, `K0*-*.md`: diseño del port), `kernel/uvm/ukc/README.md` |
| NVG-DSP | `docs/historico/diseno/D0-D1-nvgdisplay.md` |
| NVG-FBR | `docs/historico/diseno/NVGFB-00-diseno.md` |
| NVG-ACC | `kernel/accel/README.md` y `kernel/accel/docs/NVGA-*.md` |
| NVG-MTL | `docs/historico/diseno/00-INDICE.md` (diseño, empezar aquí), `metal/README.md`, `metal/core/README-*.md`, `metal/install/README.md`, `metal/video/README.md` |
| NVG-AIR | `shader/nvvm_graphics/` (README de cada carpeta; sondas `pb*` y oráculos) |
| OpenGL (NVGGL) | `gl/README.md`, `gl/gld/nvggl/` |
| Vulkan para apps | `tools/vulkan-apps.sh` (cabecera), `native/build_inproc.sh`, `tools/build_vkloader.sh` |
| CUDA / NGX | [CUDA-UVM.md](CUDA-UVM.md), `native/cuda/`, `native/ngx/`, `tools/cuinit/` |
| Píxeles de apps | `tools/pixeles/README.md` |
| Medición | `tools/medicion/README.md` (`nvg-gpu`, FPS, pipelines, VT, GL) |
| audio / selección de GPU | `kernel/audio/docs/AUDIO-00-diseno.md`, `kernel/gpusel/docs/GPUSEL-00-diseno.md` |

## Datos de hardware

`k1-results/` guarda las salidas de los arranques K1:
- `reinicioN-prep/LEEME.md` prepara cada arranque y `reinicioN-post-*` guarda su revisión (el último es reinicio26, sobre 620.85.02);
- `finalNN-*` son las entregas de usuario;
- `cucNN` y `oxNN` son las rondas de CUDA;
- `pixeles-<fecha>` son las pruebas de píxeles;
- `tanda-*/checks.txt` tiene una línea PASS/FAIL/SKIP por función.

## Histórico (docs/historico/)

Planes, tandas, inventarios y estados superados. No describen el estado actual, pero conservan la evidencia: [historico/README.md](historico/README.md).
