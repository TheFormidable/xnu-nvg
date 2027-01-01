# Índice de documentación (29-dic-2026)

Empezar por el [README](../README.md): estado, cómo funciona la pila, cómo se construye y cómo se instala. Cambios por fecha: [CHANGELOG.md](../CHANGELOG.md). Web: [`site/`](../site/index.html).

## Vigente (docs/)

| documento | para qué |
|---|---|
| [PENDIENTES.md](PENDIENTES.md) | lo que falta, ordenado por lo que lo bloquea |
| [INSTALAR.md](INSTALAR.md) | desde cero: instalar, comprobar, volver atrás y problemas (borrador del release) |
| [PRUEBAS.md](PRUEBAS.md) | lo que se afirma y su prueba (tabla generada) |
| [PROCEDENCIA.md](PROCEDENCIA.md) | origen y licencia del código |
| [MANTENER.md](MANTENER.md) | mapa del código, compilar, probar y reglas |
| [PROXIMO-PAQUETE.md](PROXIMO-PAQUETE.md) | qué entra después de `cand10` y qué comprobar al arrancar |
| [`tools/grafo.sh`](MANTENER.md#mapa-consultable-graphify) | mapa consultable del código y la documentación (Graphify, local) |
| [K1-PLAN.md](K1-PLAN.md) | arranque de desarrollo desde el USB: instalar, probar y volver atrás |
| [BUILD-INDEPENDIENTE.md](BUILD-INDEPENDIENTE.md) | entorno de compilación desde un macOS limpio (`tools/build-independent.sh`), pins, firma B2 y carpeta de una tanda |
| [AUDITORIA-REFERENCIA.md](AUDITORIA-REFERENCIA.md) | **lista única de lo abierto** frente al driver de referencia, por kext y componente |
| [COMPORTAMIENTOS-REFERENCIA.md](COMPORTAMIENTOS-REFERENCIA.md) | comportamientos del driver de referencia (1.x–3.x, sala limpia) aún sin cerrar |
| [NVIDIA-620-85.02.md](NVIDIA-620-85.02.md) | migración de versión, extracción de firmware y límites de validación. |
| [Basalt en macOS Intel](https://github.com/TheFormidable/basalt/tree/macos-intel) | puerto experimental, en su propio repositorio |
| [CUDA-UVM.md](CUDA-UVM.md) | CUDA sobre `/dev/nvidia-uvm`: estado, pruebas, `libcuda.dylib`, compilar CUDA en macOS y llama.cpp |
| [OTROS-MOTORES.md](OTROS-MOTORES.md) | Guía para quien hace un motor o una app: usar CUDA en un Mac Intel con solo su opción de CUDA, una muestra completa, qué hubo que ajustar en llama.cpp, Ollama, Strata, PolyStrata y Basalt y de quién era, y qué está validado |
| [CUDA-COMPILADOR.md](CUDA-COMPILADOR.md) | El compilador de CUDA por dentro: diferencias con `nvcc`, arquitecturas, coma flotante y sus pruebas |
| [BASALT.md](BASALT.md) | El caso Basalt completo: cómo se adaptó, qué falló, cómo se midió, coma flotante y lo que queda abierto |
| [B1-B4-INTERNO.md](B1-B4-INTERNO.md) | arranque desde el disco interno con guardia de arranque (arranque verificado por Isaac, 25-dic) |
| [B2-AMFI.md](B2-AMFI.md) | AMFI encendido: CA propia con AMFIAnchor y gemelos Mach-O firmados del cierre ELF (en uso desde reinicio3) |
| [B5-RECONSTRUIR.md](B5-RECONSTRUIR.md) | rehacer el dispositivo NVGMetal tras un Xid (`NVG_RECOVER`, por defecto en las apps y en el escritorio) |
| [A1-pageoff-sin-cerrojo.md](A1-pageoff-sin-cerrojo.md) | diseño del page-off de NVGA sin el cerrojo de la familia (fila A1) |
| [ADAPTADORES.md](ADAPTADORES.md) | norma «adaptar, no reimplementar» y qué piezas la incumplen |
| [REFACTOR.md](REFACTOR.md) | plan y reglas de la refactorización en curso |
| [REESCRITURA.md](REESCRITURA.md) | cómo se reescribe lo copiado para que sea propio |
| [INTERRUPTORES.md](INTERRUPTORES.md) | tabla generada de las variables `NVG_*` |
| [NOTAS-v0.1.0.md](NOTAS-v0.1.0.md) | borrador de notas de la versión previa (sin publicar) |
| [MACOS-27.md](MACOS-27.md) | paso a macOS 27 con Anathema: qué encaja ya, qué falta y en qué orden |
| [METAL4.md](METAL4.md) | Metal 4 en NVGMetal (apagado) |
| `stage144/` | imágenes de referencia de las pruebas de render |
| [PC3-PRESENTAR-SIN-BLIT.md](PC3-PRESENTAR-SIN-BLIT.md) | OpenGL sin el blit de Apple (`NVGGL_LAYER=1`, sin validar) |
| [B5-PRUEBA-ESCRITORIO.md](B5-PRUEBA-ESCRITORIO.md) | cómo probar la recuperación en WindowServer (PASS en reinicio35) |

## Por componente

| componente | documentos |
|---|---|
| NVG-RMP (NVGRM, UVM) | `kernel/uvm/ukc/README.md` |
| NVG-ACC | `kernel/accel/README.md` |
| NVG-MTL | `metal/README.md`, `metal/core/README-*.md`, `metal/install/README.md`, `metal/video/README.md` |
| NVG-AIR | `shader/nvvm_graphics/` (README de cada carpeta; sondas `pb*` y oráculos) |
| OpenGL (NVGGL) | `gl/README.md`, `gl/gld/nvggl/` |
| Vulkan para apps | `tools/vulkan-apps.sh` (cabecera), `native/build_inproc.sh`, `tools/build_vkloader.sh` |
| Licencia y procedencia | [PROCEDENCIA.md](PROCEDENCIA.md), [REESCRITURA.md](REESCRITURA.md), `docs/legal/`, `LICENSES/`, `NOTICE`, `THIRD-PARTY.md` |
| CUDA / NGX | [CUDA-UVM.md](CUDA-UVM.md), `native/cuda/`, `native/ngx/`, `tools/cuinit/` |
| Píxeles de apps | `tools/pixeles/README.md` |
| Medición | `tools/medicion/README.md` (`nvg-gpu`, FPS, pipelines, VT, GL) |
| audio / selección de GPU | `kernel/audio/docs/AUDIO-00-diseno.md`, `kernel/gpusel/docs/GPUSEL-00-diseno.md` |

## Datos de hardware

`k1-results/` guarda las salidas de los arranques K1:
- `reinicioN-post*/` guarda la revisión de cada arranque (último de Sequoia: reinicio37, sobre 620.85.02); las instrucciones de arranques viejos se borraron (siguen en git);
- `finalNN-*` son las entregas de usuario;
- `cucNN` y `oxNN` son las rondas de CUDA;
- `pixeles-<fecha>` son las pruebas de píxeles;
- `tanda-*/checks.txt` tiene una línea PASS/FAIL/SKIP por función.

## Histórico

Los planes, tandas, diseños de diciembre, inventarios y estados superados se borraron el 25-dic. Siguen en git:
`git show 2508c38b:docs/historico/README.md` (índice) o `git checkout 2508c38b -- docs/historico` para recuperarlos. Las rutas
`docs/historico/...` que aún citan algunos comentarios del código se leen así.
