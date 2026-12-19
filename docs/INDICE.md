# Índice de documentación (19-dic-2026)

Cambios por fecha: [CHANGELOG.md](../CHANGELOG.md).

Empezar por el [README](../README.md): cómo funciona la pila, cómo se construye y cómo se arranca.

## Vigente (docs/)

| documento | para qué |
|---|---|
| [K1-PLAN.md](K1-PLAN.md) | compilar, instalar, arrancar K1 desde el USB, pruebas B1–B11, recogida de datos y vuelta atrás; versiones instaladas hoy |
| [BUILD-INDEPENDIENTE.md](BUILD-INDEPENDIENTE.md) | entorno de compilación desde un macOS limpio (`tools/build-independent.sh`), pins de dependencias |
| [B1-B4-INTERNO.md](B1-B4-INTERNO.md) | arrancar desde el disco interno con guardia de arranque (`tools/install/xnvg_interno.sh`); pendiente del OK de Isaac |
| [B2-AMFI.md](B2-AMFI.md) | AMFI encendido: CA propia con AMFIAnchor y gemelos Mach-O firmados del cierre ELF |
| [COMPORTAMIENTOS-REFERENCIA.md](COMPORTAMIENTOS-REFERENCIA.md) | historial completo (1.x–3.x) del driver de referencia leído en sala limpia: 215 filas C/SEL/AIR con su estado y su sonda |
| [B5-RECONSTRUIR.md](B5-RECONSTRUIR.md) | rehacer el dispositivo NVGMetal tras un Xid (`NVG_RECOVER=1`) |
| [PENDIENTES.md](PENDIENTES.md) | (superado por AUDITORIA-REFERENCIA) inventario del 14-dic por componente y prioridad |
| [AUDITORIA-REFERENCIA.md](AUDITORIA-REFERENCIA.md) | **lista única de lo que falta** frente a la referencia vigente (3.4.1+, 15-dic): RMP, FBR, ACC, MTL, AIR, vídeo, GL, audio |
| [PARIDAD-PORCENTAJE.md](PARIDAD-PORCENTAJE.md) | % de código, activo y validado en GPU por kext (generado por `tools/paridad_pct.py`; K1 15-dic) |
| [../tools/pixeles/README.md](../tools/pixeles/README.md) | pruebas con los píxeles de apps reales en pantalla |
| [TANDA-SIGUIENTE.md](TANDA-SIGUIENTE.md) | tanda del 15-dic (instalada): qué entró y cómo se comprobó. El próximo arranque está en `k1-results/reinicio3-prep/LEEME.md` |
| [RECHAZOS.md](RECHAZOS.md) | rechazos de NVGMetal quitados y oráculos CPU/GPU que los respaldan |
| [WEBGL.md](WEBGL.md) | WebGL en navegadores (VSBM): causas y arreglos |
| [AIR2NVVM-PORCENTAJE.md](AIR2NVVM-PORCENTAJE.md) | cobertura de intrínsecos AIR traducidos |
| [AUDITORIA-VISUAL.md](AUDITORIA-VISUAL.md) | auditoría 14-dic de fallos visuales frente a la referencia: 12 hallazgos y orden de arreglo |
| [TANDA-FUNCIONAL.md](TANDA-FUNCIONAL.md) | (superado por TANDA-SIGUIENTE) tanda única "driver funcional" (14-dic): reparto por hilo, referencia frente a K1 0642, orden del próximo arranque |
| [PARIDAD-REFERENCIA.md](PARIDAD-REFERENCIA.md) | comparación funcional con el driver de referencia, por familias |
| [ADAPTADORES.md](ADAPTADORES.md) | norma «adaptar, no reimplementar» y qué piezas la incumplen |
| [RAMAS-INTEGRADAS.md](RAMAS-INTEGRADAS.md) | qué se integró de cada rama y qué se descartó |
| [RAMAS-BORRADAS.md](RAMAS-BORRADAS.md) | ramas borradas el 11-dic con su SHA (lo lee `tools/borrar_ramas.sh`) |
| [CUDA-UVM.md](CUDA-UVM.md) | CUDA sobre `/dev/nvidia-uvm`: estado, pruebas, `libcuda.dylib` y llama.cpp |
| [STAGE-144.md](STAGE-144.md) | prueba de render fuera de pantalla por el ICD propietario (referencia; imágenes en `stage144/`) |

## Por componente

| componente | documentos |
|---|---|
| NVG-RMP (NVGRM, UVM) | `kernel/docs/` (`K1-primer-arranque.md` = diario de los arranques K1 1.º–13.º (4-dic) y sus switches; los posteriores están en `k1-results/` y en PENDIENTES, `K-UVM-nvgrm.md`, `K0*-*.md` diseño del port), `kernel/uvm/ukc/README.md` |
| NVG-DSP | `kernel/display/docs/D0-D1-nvgdisplay.md` |
| NVG-FBR | `kernel/nvgfb/docs/NVGFB-00-diseno.md` |
| NVG-ACC | `kernel/accel/README.md` y `kernel/accel/docs/NVGA-*.md` |
| NVG-MTL | `metal/docs/00-INDICE.md` (diseño, empezar aquí), `metal/README.md`, `metal/core/README-*.md`, `metal/install/README.md`, `metal/video/README.md` |
| NVG-AIR | `research/nvvm_graphics/` (README de cada carpeta; sondas `pb*` y oráculos) |
| OpenGL (NVGGL) | `gl/docs/00-diseno-gl-zink.md`, `gl/README.md` |
| audio / selección de GPU | `kernel/audio/docs/AUDIO-00-diseno.md`, `kernel/gpusel/docs/GPUSEL-00-diseno.md` |
| CUDA / NGX / latencia | `s148/` (`fence-latency.md`, `ngx/`) |

## Datos de hardware

`k1-results/`: salidas de los arranques K1 (`reinicioN-prep/LEEME.md` prepara cada arranque, el último es reinicio7 con `gamma-reinicio7-20261217-1900`; `finalNN-*` son las entregas de usuario; `cucNN` las rondas de CUDA; `pixeles-<fecha>` las pruebas de píxeles; `tanda-<fecha>/checks.txt` con una línea PASS/FAIL/SKIP por función desde el 15-dic, MetalTest, oráculos, PAT/PCIe, recogidas); `kernel/k1/runs/`: arranque 1 y NVGFB.

## Histórico (docs/historico/)

Stages 0.1–144 del runtime ELF y del RM, planes de escritorio y de independencia superados, y notas de ChatGPT. No describen el estado actual: ver [docs/historico/README.md](historico/README.md).
