# Usar otro motor de inferencia con nuestro CUDA (macOS Intel)

Para autores y usuarios de motores de inferencia: cómo compilar un motor con backend CUDA y ejecutarlo en una GPU NVIDIA en macOS Intel con xnu-nvg. Las librerías son las de NVIDIA para Linux, sin modificar; nuestro código solo adapta la ABI.

*English quick start: [al final](#quick-start-english).*

## Los cinco motores, de un vistazo (25-dic-2026)

Cinco motores de inferencia corren ya con este CUDA en un Mac Intel con una RTX 5050. El 24-dic se pusieron al día con la última versión de su autor. Lo que hubo que cambiar en cada uno no está en este repositorio: vive en una rama de un fork.

| Motor | Parte de | Rama con los cambios | Qué hubo que cambiar | Su paquete, en la RTX 5050 (25-dic) |
| --- | --- | --- | --- | --- |
| [llama.cpp](#llamacpp) | [ggml-org/llama.cpp](https://github.com/ggml-org/llama.cpp), commit `b13705` | Ninguna | Nada: compila sin modificar | 54,6 t/s con Qwen3.5-9B Q4_K_M |
| [Ollama](#ollama) | [ollama/ollama](https://github.com/ollama/ollama), `v0.40.25` | [`mac-intel-cuda`](https://github.com/TheFormidable/ollama/tree/mac-intel-cuda) | Una línea, para que no descarte una tarjeta más nueva que su código | 54,7 t/s con el mismo modelo, las 33 capas en la tarjeta |
| [Strata](#strata-original-motor-strata-forma-q4_lite-para-qwen4) | [Niko1221/Strata](https://github.com/Niko1221/Strata), commit `64056e7d` (versión 0.2.42) | [`mac-intel-cuda-64056e7d`](https://github.com/TheFormidable/Strata/tree/mac-intel-cuda-64056e7d) | 20 archivos: uno del motor, los guiones de compilar, reconocer un Mac Intel con NVIDIA y la app | De 43 a 45 t/s con Qwen4-35B |
| [PolyStrata](#polystrata-strata-poly) | [simplexai-labs/PolyStrata](https://github.com/simplexai-labs/PolyStrata), commit `739e18e9` | [`experimental/macos-intel-cuda-739e18e`](https://github.com/TheFormidable/PolyStrata/tree/experimental/macos-intel-cuda-739e18e) | Los guiones de compilar, una cabecera y una ruta sin TMA | 49,3 t/s con Qwen3.5-9B |
| [Basalt](#basalt-experimental) (experimental) | [jesdga95/basalt](https://github.com/jesdga95/basalt), commit `354283a` | [`macos-intel-354283a`](https://github.com/TheFormidable/basalt/tree/macos-intel-354283a) | 52 archivos: una capa para macOS y lo que clang y CUDA 12.9 piden distinto | 74,1 t/s con Qwen4-35B-A3B en NVFP4 (52,4 en la primera petición) |

Cómo leer esas cifras:

- Son las de los **paquetes publicados**, medidas el 25-dic-2026 con el driver 620.85.02, en pruebas cortas: una corrida de llama.cpp, de Ollama y de Basalt, y dos de Strata; de PolyStrata no consta cuántas. La tarjeta no apuntó ningún error (Xid) nuevo.
- **No comparan los motores entre sí.** Cada una es de un modelo, una pregunta y una longitud distintos. La comparación hecha con el mismo modelo y las mismas preguntas es la del 23-dic, con las versiones anteriores: [más abajo](#basalt-strata-y-polystrata-con-el-mismo-modelo).
- **Una prueba así de corta se mueve mucho con lo que haga el Mac a la vez.** El paquete de Strata dio de 43 a 45 t/s con el Mac con poca carga y de 28 a 39 con el Mac cargado.
- Strata y PolyStrata se habían ejecutado antes compilados en el Mac de pruebas, una corrida de cada uno: 52,8 t/s (32 tokens) y 43,7 (24 tokens), y escribieron texto coherente. También lo escribieron llama.cpp y Ollama desde su paquete. De los paquetes de Strata, de PolyStrata y de Basalt consta que generaron y a qué velocidad, no la lectura de su texto.
- Basalt dio 52,4 t/s en la primera petición y 74,1 en la segunda, con los perfiles de expertos que trae el paquete y que el motor encuentra solo. Un paquete anterior no los traía y hubo que pasarle uno con `--expert-profile`: 50,3 y 80,1.
- La primera vez que un motor carga un modelo va mucho más lento, porque el driver compila sus núcleos y los guarda: llama.cpp dio 15,9 t/s la primera vez y 54,6 la siguiente.
- No consta con qué orden ni con cuántas capas en la tarjeta se midió llama.cpp, ni la orden, los tokens y las capas con que se probaron los paquetes de Strata y de PolyStrata.

**Paquetes ya compilados.** Cada motor tiene un paquete para Mac Intel en la *Release* `mac-intel-0.1` de su fork, publicada el 25-dic como versión previa: [llama.cpp](https://github.com/TheFormidable/llama.cpp/releases/tag/mac-intel-0.1), [Ollama](https://github.com/TheFormidable/ollama/releases/tag/mac-intel-0.1), [Strata](https://github.com/TheFormidable/Strata/releases/tag/mac-intel-0.1), [PolyStrata](https://github.com/TheFormidable/PolyStrata/releases/tag/mac-intel-0.1) y [Basalt](https://github.com/TheFormidable/basalt/releases/tag/mac-intel-0.1). Qué trae cada uno y cómo se instala: [Paquetes ya compilados](#paquetes-ya-compilados).

**No verificado** a 25-dic:

- La app de Ollama abierta, con su servidor, y su `instalar-ollama-app.command`. Lo que se midió fue el programa `ollama` que lleva dentro.
- La app de Strata instalada desde su fichero ya compilado (`intel-app.tar.gz`) y generando texto, y su `install_app.sh`, que desde el 25-dic baja el motor de la *Release*. Compilada en el Mac de pruebas, la app abre, sin motor instalado.
- Instalar cualquiera de los paquetes desde cero (`instalar.command`), en un Mac que no tenga nada.
- De Basalt con esta versión: `basalt-bench`, sus pruebas de núcleos y la comparación con los otros motores.
- Cualquier tarjeta que no sea la RTX 5050, y cualquier otro equipo.

## La forma sencilla

```sh
git clone --branch claude/nvga-24H241 https://github.com/TheFormidable/xnu-nvg.git ~/xnu-nvg   # si aún no lo tienes
~/xnu-nvg/tools/xnvg-cuda setup                       # una vez, sin sudo y sin usar la GPU

cd tu-motor                                           # tu proyecto, sin tocarlo
~/xnu-nvg/tools/xnvg-cuda cmake -B build              # el cmake de siempre, con tus opciones
~/xnu-nvg/tools/xnvg-cuda cmake --build build -j 8
```

No hay que cambiar el código ni el `CMakeLists.txt`: `project(... LANGUAGES CUDA)`, `enable_language(CUDA)`, `find_package(CUDAToolkit)` y las opciones de `nvcc` que el proyecto ya pasa funcionan tal cual.

| Tu proyecto usa | Qué hacer |
| --- | --- |
| CMake | `xnvg-cuda cmake ...`, o tu propio cmake con `-DCMAKE_TOOLCHAIN_FILE=~/xnu-nvg/vendor-local/cuda-sdk/toolchain.cmake` (probado con CMake 3.28 y 3.31) |
| Makefile que llama a `nvcc` | `eval "$(~/xnu-nvg/tools/xnvg-cuda env)"` y luego `make`: pone `nvcc` en el PATH y define `CUDA_HOME` y `CUDA_PATH` |
| Un archivo suelto | `~/xnu-nvg/tools/xnvg-cuda c++ -O2 programa.cu -o programa -lcudart` |

- **Para compilar** basta un Mac Intel con macOS 15 y las Command Line Tools de Apple (`xcode-select --install`; en el Mac de GitHub se probó con las de Xcode 16.4). No hace falta la tarjeta ni tener xnu-nvg instalado: los compiladores de NVIDIA se cargan sin tocar el driver. **Para ejecutar**, sí ([Requisitos](#requisitos-para-ejecutar)).
- En un Mac sin nada, `setup` descarga unos 5 GB y ocupa unos 16 GB (más de la mitad es el compilador LLVM). Con `export NVG_TOOLKIT_NO_EXTRAS=1` antes (sin cuFFT, cuRAND, cuSPARSE, cuSOLVER, NPP, nvJPEG, CUPTI ni cuDNN) son unos 3 GB y 13 GB, y tarda entre 9 y 15 minutos en un Mac de GitHub. Para añadirlas después, `setup` otra vez sin la variable. Los 16 GB se midieron en el Mac de GitHub; los 13 GB, en Linux; las descargas, sumándolas.
- Todo queda dentro del clon: lo descargado en `vendor-local/` y nuestras librerías en `build/`. No instala nada en el sistema ni usa la carpeta de otro clon. Para guardarlo en otro disco, `export NVG_VENDOR_ROOT=/ruta` antes del primer `setup`: `vendor-local` queda como enlace a esa carpeta.
- Tras actualizar el clon (`git pull`), `setup` otra vez monta el árbol con el compilador nuevo, pero no vuelve a compilar nuestro cargador si ya está. Si la actualización cambió `native/`, pídelo: `NVG_CUDA_REBUILD=1 ~/xnu-nvg/tools/xnvg-cuda setup`.
- Lo normal es un `vendor-local` por clon. Si varios clones comparten uno (con un enlace hecho a mano), el árbol de CUDA sirve al último que hizo `setup`, que lo avisa: lo que se compile con él usará el `build/` de ese clon.
- Un proyecto mínimo de muestra está en [`native/cuda/example`](../native/cuda/example). `xnvg-cuda test` lo compila con CMake y con `nvcc`.

### En GitHub Actions

Un autor puede compilar su motor para Mac Intel sin tener el equipo. Adaptado de nuestro CI ([`cuda-toolchain.yml`](../.github/workflows/cuda-toolchain.yml)), que hace lo mismo con el repositorio ya clonado:

```yaml
jobs:
  mac-intel-cuda:
    runs-on: macos-15-intel
    env:
      NVG_TOOLKIT_NO_EXTRAS: 1        # quítalo si tu motor usa cuDNN, cuFFT, cuSPARSE...
    steps:
      - uses: actions/checkout@v4
      - run: git clone -q --depth 1 --branch claude/nvga-24H241 https://github.com/TheFormidable/xnu-nvg.git "$RUNNER_TEMP/xnu-nvg"
      - run: $RUNNER_TEMP/xnu-nvg/tools/xnvg-cuda setup
      - run: |
          $RUNNER_TEMP/xnu-nvg/tools/xnvg-cuda cmake -B build -DCMAKE_BUILD_TYPE=Release
          $RUNNER_TEMP/xnu-nvg/tools/xnvg-cuda cmake --build build -j 4
```

Lo compilado así hay que [prepararlo para repartirlo](#repartir-lo-compilado).

### Qué instala

NVIDIA no publica `nvcc` para macOS. `setup` monta un árbol de toolkit en `vendor-local/cuda-sdk` con:

- `bin/nvg-cuda-clang++`: el compilador CUDA. Es el clang de LLVM 19.1.7 con todo lo de [«Qué hace por dentro»](#qué-hace-por-dentro) ya puesto.
- `bin/nvcc`: el mismo compilador con el nombre y las opciones de `nvcc`.
- `toolchain.cmake`: le dice a CMake que use los dos.
- `bin/ptxas` y `bin/fatbinary`: llaman al compilador de PTX y a `libnvfatbin` de NVIDIA.
- `include/` (cabeceras de CUDA 12.9) y `lib/` (nuestras `.dylib`, detrás de las cuales están las librerías de NVIDIA).

### Estado de la forma sencilla (25-dic-2026)

| Qué | Linux (nube, clang 18) | Mac Intel de GitHub, sin tarjeta ni driver | Mac con RTX 5050 |
| --- | --- | --- | --- |
| `setup` | No aplica | Funciona: sin las librerías extra y, al repetirlo, con ellas | Funciona: en un clon nuevo, con las librerías extra (8 min, 15 GB) |
| Proyecto de ejemplo, con CMake y con `nvcc` | Compila | Compila | Compila y **pasa en la tarjeta**, de las dos formas: 1 048 576 valores iguales a los de la CPU |
| llama.cpp **sin modificar** (commit `b4db4ebf`): `llama-completion` y `test-backend-ops` | Compila | Compila (35 a 48 min) | Compila (21 min con 3 trabajos) y **pasa en la tarjeta**: `test-backend-ops` 24 832 de 24 832, en siete arranques, y Qwen3.5-9B Q4_K_M, con 31 de 33 capas en la tarjeta, a 38 a 40 t/s. Recompilado con la herramienta del 24-dic pasa igual y genera a la misma velocidad ([comparación](#comparar-dos-compilaciones-en-la-tarjeta)) |
| Ollama (`v0.40.25`): `ollama`, `llama-server` y `llama-quantize` | Sin probar | Compila (43 min) | Con la línea de [su rama](#ollama), el `ollama` del paquete **genera en la tarjeta**: Qwen3.5-9B Q4_K_M con las 33 capas, 54,7 t/s (25-dic, una corrida), y 52,7 en [macOS 26.7.5](#macos-26). Sin esa línea compila igual, pero su código descarta una RTX 50 |
| El ejemplo para **sm_120a**, con clang 23.1.7 ([código propio para la serie RTX 50](#código-propio-para-la-serie-rtx-50-sm_120)) | Compila | Compila | Compila y **pasa en la tarjeta** con su código sm_120: 1 048 576 valores iguales, también con la compilación de PTX desactivada |
| llama.cpp **sin modificar** para sm_120a, con clang 23.1.7 | Compila | Compila (38 min) | Compila (19 min con 3 trabajos) y **pasa en la tarjeta** con la compilación de PTX desactivada: `test-backend-ops` 24 832 de 24 832 (8,5 min) y Qwen3.5-9B Q4_K_M, con 31 de 33 capas en la tarjeta, a 37,5 t/s. Una vez |
| El ejemplo y llama.cpp **sin modificar** para sm_120a, con clang 20.1.7 | Compilan el ejemplo y la parte de tarjeta de llama.cpp | Compilan (llama.cpp entero, 41 min) | **No validado físicamente** |
| [Basalt](#basalt-experimental) (`354283a`) **con los cambios de [su rama para macOS](https://github.com/TheFormidable/basalt/tree/macos-intel-354283a)**, para sm_120, con clang 23.1.7 (experimental) | Sin probar con esta versión (de la anterior, `f570e79`, compilan los tres archivos comprobados) | Compila (38 min con la preparación) | El paquete publicado **genera en la tarjeta** con un modelo de 34 GB: 52,4 t/s en la primera petición y 74,1 en la segunda (25-dic, una corrida). La versión anterior se compiló en este Mac y se midió más ([su apartado](#basalt-experimental)). Con cosas abiertas |

En el Mac de GitHub, sin driver, el ejemplo ya compilado no se cuelga al ejecutarlo: termina con `CUDA_EXAMPLE REFUSED ... = 100` y el motivo (`XnuNvgRM service absent`). Allí también pasan `setup` llamado desde otra carpeta, un proyecto que pide la arquitectura `native` (queda configurado para sm_90) y el segundo `setup` que añade las librerías extra: el cargador recibe sus módulos y la sonda que las enlaza todas compila.

En el Mac con la tarjeta (driver 620.85.02) esta guía se repitió entera desde un clon nuevo, con [`tools/probar-guia-cuda.sh`](../tools/probar-guia-cuda.sh): preparar, compilar, el ejemplo de las dos formas, `test-backend-ops` y Qwen. Después, cada vez que cambiaron nuestros módulos del kernel (el driver de NVIDIA es siempre el mismo), el ejemplo y `test-backend-ops` se repitieron con lo ya compilado: **siete corridas en siete arranques**, del 22 al 25-dic, las siete con 24 832 de 24 832 (de 8 a 20 min) y sin ningún Xid mientras corrían. Qwen3.5-9B con 31 de 33 capas dio 39,9, 38,3 y unos 39 t/s en los tres primeros arranques, una corrida cada vez: no sirven para comparar arranques. En la quinta corrida el ejemplo iba ya compilado con la herramienta del 24-dic, y en la sexta se recompiló con ella llama.cpp entero y se comparó con el de antes ([resultado](#comparar-dos-compilaciones-en-la-tarjeta)). La séptima (reinicio28, sin nadie delante) repitió el ejemplo, `test-backend-ops`, la sonda de CUPTI y esa comparación.

**No validado físicamente:** el código para sm_120 hecho con clang 20.1.7 (compila; no se ha ejecutado en la tarjeta) y cualquier tarjeta que no sea la RTX 5050. La nueva forma de traducir `-use_fast_math`, las seis funciones rápidas y el cambio de las fusiones sí están validados en la tarjeta: con su propia prueba ([coma flotante](#coma-flotante), clang 19.1.7 y 23.1.7) y con llama.cpp `b4db4ebf` recompilado con la herramienta nueva, que pasa `test-backend-ops` entero y genera a la misma velocidad que el de antes ([comparación](#comparar-dos-compilaciones-en-la-tarjeta)). Compilados con ella han corrido además el ejemplo, tres pruebas de núcleos de Basalt y, el 25-dic, llama.cpp `b13705` y Basalt `354283a` generando texto ([arriba](#los-cinco-motores-de-un-vistazo-25-dic-2026)). Strata y PolyStrata no usan esa traducción: compilan con su propio guion. [Basalt](#basalt-experimental) tiene su propio estado, más abajo. El compilador y la herramienta tienen además pruebas de host, sin GPU (`native/cuda/tools/test_cuda_driver.sh`, `tools/test_xnvg_cuda.sh`).

## Qué está validado en la tarjeta

| Qué | En GPU (RTX 5050) |
| --- | --- |
| libcuda, libcudart, NVRTC, cuBLAS, NVML, memoria unificada | Sí ([CUDA-UVM.md](CUDA-UVM.md)) |
| llama.cpp + Qwen3.5-9B Q4_K_M, `test-backend-ops` | Sí, con `tools/cuda-llama.sh` (driver 620.85.02: 33/33 capas ~54 t/s, con y sin memoria unificada; 32/33 ~42 t/s; 14 980 OK) |
| Lo mismo **sin modificar**, compilado con `xnvg-cuda` | Sí: la pasada completa de `test-backend-ops`, 24 832 de 24 832, en siete arranques (22 a 25-dic), y Qwen con 31/33 capas a 38 a 40 t/s. En [macOS 26.7.5](#macos-26) pasa igual, y Qwen con 33/33 va a 54,2 t/s (31-dic). Recompilado con la herramienta del 24-dic pasa igual y va igual de rápido ([comparación](#comparar-dos-compilaciones-en-la-tarjeta)). El proyecto de ejemplo también |
| PolyStrata (`strata-poly`), primera versión (22-dic), + Qwen3.5-9B Q4_K_M | Sí: mismos tokens que llama.cpp, 50,3 t/s. Pruebas CUDA: 60 de 248 corridas (50 pasan, 8 se omiten, 2 fallan) |
| PolyStrata y Strata original (motor `strata`, `q4_lite`), primeras versiones (22-dic), + Qwen4-35B-A3B IQ2_XXS | Generan, sin Xid, en una sola corrida: 60–63 y 36–43 t/s. Sin comparar con CPU |
| Los cinco motores puestos al día el 24-dic: llama.cpp `b13705`, Ollama `v0.40.25` con una línea, Strata `64056e7d`, PolyStrata `739e18e9` y Basalt `354283a` | Generan sin Xid desde su paquete publicado, en pruebas cortas (25-dic): 54,6, 54,7, de 43 a 45, 49,3 y 74,1 t/s, cada uno con su modelo ([cómo leerlas](#los-cinco-motores-de-un-vistazo-25-dic-2026)). Las apps de Ollama y de Strata generando texto, y una instalación desde cero: no verificado |
| Las apps de escritorio | La de Strata anterior (0.2.39) cargó Qwen4-35B y chateó (23-dic); la del 24-dic compila y abre. La de PolyStrata anterior carga el modelo y chatea por su API. Generar texto desde la app de Strata nueva o desde la de Ollama, y con clics: no verificado |
| cuRAND, cuFFT, cuSPARSE, cuSOLVER, NPP, nvJPEG, cuDNN 9 | Sí, una prueba básica de cada una verificada por CPU (`tools/cuda-libs-prueba.sh`, driver 620.85.02; cuDNN sobre reinicio17) |
| CUPTI (trazado de actividad y callbacks) | Sí en la RTX 5050 con la versión 13.0.85, la que deja `setup` (25-dic): admite la tarjeta y entrega los registros de las copias de memoria. Un programa incluye `<nvg_cupti_cuda12.h>` en vez de `<cupti.h>`. Los demás tipos de actividad y los callbacks: no validados físicamente. La 12.9.79, la de antes, no admite esa tarjeta ([detalle](CUDA-UVM.md#cupti-y-la-rtx-5050)) |
| nvperf (métricas de hardware del Profiler API), NCCL (varias GPUs) | No conectadas |

## Requisitos para ejecutar

- macOS 15, o macOS 26.7.5, en Intel/AMD x86-64 con xnu-nvg instalado, y el NVGRM compilado con `--uvm` (`ioreg -r -c XnuNvgRM -d 1 | grep xnvg-uvm` debe decir `ready`).
- Las cifras de esta guía son de macOS 15 (Sequoia), salvo las del apartado siguiente.
- Una tarjeta que el driver maneje. Todo lo de arriba está probado solo en una RTX 5050.
- El toolkit preparado en ese Mac (`xnvg-cuda setup`): los programas cargan las librerías desde `build/` del clon.

### macOS 26

**llama.cpp y Ollama van como en Sequoia** (macOS 26.7.5, RTX 5050, driver 620.85.02; el modelo es siempre Qwen3.5-9B Q4_K_M, con las 33 capas en la tarjeta).

| Qué | macOS 26.7.5 | Sequoia |
| --- | --- | --- |
| llama.cpp `b4db4ebf` sin modificar | 53,2 t/s (28-dic, media de cuatro corridas) y 54,2 (31-dic, una) | 53,7 t/s |
| Lo mismo con la memoria unificada | 53,5 t/s (28-dic) y 53,8 (29-dic) | 53,0 t/s |
| `test-backend-ops`, su prueba de operaciones, entera | 24 832 de 24 832 (31-dic, 9 min) | 24 832 de 24 832, en siete arranques |
| Ollama `v0.40.25` con [su línea](#ollama) | 52,7 t/s (31-dic, una corrida) | 54,7 t/s (25-dic, una corrida) |

llama.cpp escribe el mismo texto que en Sequoia, y no hubo ningún Xid ([28-dic](../k1-results/cuda-20261228-macos26/RESUMEN.md), [31-dic](../k1-results/cuda-20261231-cand13/RESUMEN.md)). La tanda de CUDA pasa también, entera ([CUDA-UVM.md](CUDA-UVM.md#la-tanda-de-cuda)). Strata, PolyStrata y Basalt generaron el 30-dic, sin comparar su velocidad con la de Sequoia. Las apps de escritorio generando texto: sin pasar en macOS 26.

Compilar es igual que en macOS 15. Un clon anterior a `c9a5ee5c` se para a medias en `xnvg-cuda setup` si el Mac tiene un Xcode más viejo que el sistema (visto con Xcode 26.2 en macOS 26.7.5): una de las pruebas de la preparación se compila con el ASan de Xcode, que ahí no arranca ni con un programa vacío. Con un clon al día se compila sin ASan, y lo dice.

## Arquitectura de la tarjeta

- Por defecto se compila para **sm_90**, lo validado en la RTX 5050. El clang por defecto (LLVM 19.1.7) no escribe nada más nuevo, así que el driver compila ese PTX para la tarjeta al cargarlo. Por eso la primera ejecución tarda minutos; luego va a la caché.
- Regla de NVIDIA: el PTX de una arquitectura solo sirve para tarjetas de esa capacidad o mayor. Un programa compilado para sm_90 no arranca en una RTX 20, 30 o 40 (sm_75, sm_86, sm_89). Para esas, `-DCMAKE_CUDA_ARCHITECTURES=75` (o `export NVG_CUDA_ARCH=sm_75` sin CMake). **Sin probar:** no tenemos esas tarjetas.
- `native` vale 90. Una arquitectura más nueva de lo que escribe el clang del árbol pasa a la más nueva que sí escribe, con un aviso: con el clang por defecto, sm_120 pasa a sm_90.
- `NN-real` de CMake pide solo el binario, sin PTX. Aquí el PTX se queda siempre: de un programa compilado para sm_90, una tarjeta más nueva no puede usar otra cosa.

### Código propio para la serie RTX 50 (sm_120)

El tope de sm_90 lo pone clang 19, no NVIDIA: el compilador de PTX del driver 620.85.02 genera código para sm_120 y sm_120a. `setup` puede traer un clang más nuevo, que escribe esas arquitecturas:

```sh
NVG_CUDA_LLVM=20.1.7 ~/xnu-nvg/tools/xnvg-cuda setup        # una vez; o 23.1.7
~/xnu-nvg/tools/xnvg-cuda cmake -B build -DCMAKE_CUDA_ARCHITECTURES=120
~/xnu-nvg/tools/xnvg-cuda cmake --build build -j 8
```

| `NVG_CUDA_LLVM` | Qué clang es | Descarga | Escribe |
| --- | --- | --- | --- |
| sin nombrar | LLVM 19.1.7, binario oficial. El validado en la tarjeta | La de siempre | Hasta sm_90. PTX 8.5 |
| `20.1.7` | El último binario oficial de LLVM para Mac Intel | 1,5 GB más | Además sm_100, sm_120 y sm_120a. PTX 8.7 |
| `23.1.7` | El de conda-forge (LLVM no publica binario): 13 paquetes, cada uno con su SHA-256, que instala micromamba dentro de `vendor-local` | 90 MB más | Lo mismo, con PTX 8.8, y compila código que el 20 no: `__ldcs`, `__ldcg`, `__stcs` y `__stwt`, por ejemplo |

- El árbol guarda la elección: los `cmake`, `c++` y `setup` siguientes usan ese clang sin nombrarlo. `NVG_CUDA_LLVM=19.1.7` en otro `setup` vuelve al de antes.
- Qué cambia: el programa lleva código de NVIDIA para esa tarjeta, que el driver no tiene que compilar al cargarlo, y puede usar lo que solo existe ahí. `120a` añade las instrucciones FP4 de Blackwell; llama.cpp cambia 120 por 120a él solo.
- Ese programa es solo para la serie RTX 50. Sin la opción de arquitectura se sigue compilando para sm_90, también con estos clang.
- `xnvg-cuda test` compila entonces el ejemplo también para sm_120a y dice cómo ejecutarlo en la tarjeta.
- Límites. El PTX que escribe clang depende del toolkit, que aquí es CUDA 12.9: lo que pida PTX 9.x (por ejemplo `cvt.rn.bf16x2.e2m1x2`, que pide 9.2) no compila así. Enlazar código de tarjeta entre archivos (`-rdc=true`) sigue sin poderse: no existe `nvlink` para macOS.
- El compilador de PTX del driver 620.85.02 acepta sm_75, 80, 86 a 90, 100, 103, 110, 120 y 121, las variantes `a` de 90, 100, 103, 120 y 121, y varias a la vez (`"75;89"`). Rechaza sm_50 a sm_72, y con ellas los valores `all` y `all-major` de CMake.
- Cómo saber qué corre: `strings -a libmotor.dylib | grep '^\.target'` dice para qué arquitectura es el PTX que lleva un binario, y con `CUDA_DISABLE_PTX_JIT=1` delante del programa el driver de NVIDIA no compila PTX. Si así funciona, corre con su código propio; si no, termina con el error 223 (`PTX JIT compilation was disabled`).
- **Estado (23-dic-2026).** En el Mac con la RTX 5050, el ejemplo compilado para sm_120a con clang 23.1.7 lleva código sm_120 y su PTX, y **pasa en la tarjeta**: 1 048 576 valores iguales a los de la CPU. Lo que corre es ese código: con `CUDA_DISABLE_PTX_JIT=1` pasa igual, y el mismo ejemplo compilado para sm_90 es rechazado con el error 223. Además, la caché de núcleos compilados del driver (`~/.nv`) ganó un archivo la primera vez que se ejecutó el de sm_90 y ninguno con el de sm_120a. Una corrida de cada caso, sin Xid. En un ejemplo tan pequeño no se nota en el tiempo (1,2 a 1,4 s todos).
- **Un motor entero.** llama.cpp sin modificar (`b4db4ebf`), compilado para sm_120a con ese clang en el mismo Mac (`-DCMAKE_CUDA_ARCHITECTURES=120`; 19 min con 3 trabajos): sus 166 archivos de tarjeta llevan código sm_120 y su PTX (versión 8.8, sm_120a). En la RTX 5050, con `CUDA_DISABLE_PTX_JIT=1`, `test-backend-ops` da 24 832 de 24 832 (8,5 min) y Qwen3.5-9B Q4_K_M genera con 31 de 33 capas a 37,5 t/s. Ningún Xid. Una corrida.
- **Qué se gana: el primer arranque.** El llama.cpp de sm_90, con la caché de núcleos vacía (`CUDA_CACHE_PATH=una-carpeta-nueva` delante del programa), tardó 62,4 s en la primera evaluación (los 10 tokens de la pregunta) y 69,8 s en total; el driver dejó en esa carpeta 17 archivos (25 MB) de núcleos compilados. El de sm_120a, que no compila nada (`CUDA_DISABLE_PTX_JIT=1`), 0,12 s y 6,6 s con la misma pregunta. Esa espera es la de la primera vez que el driver ve esos núcleos; después los toma de su caché (`~/.nv`). Una corrida de cada caso, y la de sm_90 fue con 33 capas en vez de 31 por un error del guion de prueba (la tarjeta quedó con 717 MiB libres): sus 17,3 t/s no sirven para comparar velocidades.
- **Al generar van igual.** Medido aparte (23-dic por la noche, ya con otros módulos del kernel nuestros): los dos programas alternados, tres veces cada uno, con las mismas 31 capas (`-ngl 31`; la tarjeta usó 5,3 GiB, como en la corrida anterior de 31 capas), 255 tokens y la caché caliente. El de sm_90 dio 39,00, 38,19 y 39,05 t/s; el de sm_120a, sin dejar compilar PTX, 39,21, 39,21 y 39,14. Con la caché ya caliente, la primera evaluación sigue siendo algo más corta con sm_120a: de 0,09 a 0,17 s, frente a 0,25 a 0,26 s. Cada programa repite su texto exacto, pero los dos textos no son iguales entre sí: son dos compilaciones del mismo código y no dan los mismos decimales. Ningún Xid.
- En el Mac de GitHub pasan, con clang 23.1.7 y con clang 20.1.7, `setup`, el ejemplo para sm_120a y llama.cpp sin modificar para sm_120 (38 y 41 min). En la nube (Linux, con el compilador de NVIDIA) compilan también, con clang 20.1.7, el ejemplo para sm_120a y la parte de tarjeta de llama.cpp. **No validado físicamente:** lo hecho con clang 20.1.7 no se ha ejecutado en la tarjeta.

## Cómo se portó cada motor

### llama.cpp

**Ruta sencilla**, sin cambiar ninguna línea de llama.cpp. Validada en la tarjeta con el commit `b4db4ebf` ([estado](#estado-de-la-forma-sencilla-25-dic-2026)); el CI compila además `test-backend-ops`:

```sh
git clone https://github.com/ggml-org/llama.cpp && cd llama.cpp
~/xnu-nvg/tools/xnvg-cuda cmake -B build -DCMAKE_BUILD_TYPE=Release -DGGML_CUDA=ON -DGGML_METAL=OFF -DGGML_OPENMP=OFF -DLLAMA_BUILD_SERVER=OFF
~/xnu-nvg/tools/xnvg-cuda cmake --build build --target llama-completion -j 8
```

`-DGGML_METAL=OFF` y `-DGGML_OPENMP=OFF` son de llama.cpp en un Mac, no de CUDA: por defecto activa Metal y busca OpenMP.

Si el Mac tiene el OpenSSL de Homebrew, llama.cpp lo enlaza (pasó en el Mac de GitHub, con `/usr/local/opt/openssl@3`) y el programa no arranca en un Mac que no lo tenga. Para repartirlo, añade `-DLLAMA_OPENSSL=OFF` (así pasa la comprobación de `empaquetar.sh` en el Mac de GitHub): queda sin HTTPS, que llama.cpp usa para descargar modelos.

#### Que quepan todas las capas

Con una parte del modelo en la CPU, la velocidad cae: Qwen3.5-9B Q4_K_M da 53,7 t/s con sus 33 capas en la tarjeta, de 38 a 40 con 31 y 35,5 con 30.

- **Con 5450 MiB de memoria de vídeo libres o más:** `-ngl 99 -fit off -ub 256 -c 2048`. El programa llena unos 5350 MiB; con `-ub 512`, que es lo que llama.cpp pone si no se dice, unos 250 más.
- **Con menos:** `GGML_CUDA_ENABLE_UNIFIED_MEMORY=1` delante de la misma orden. Es la memoria unificada de CUDA y va a la misma velocidad.
- **Sin esas opciones, llama.cpp deja 1024 MiB sin usar** y, para conseguirlo, puede dejar en la CPU parte de una capa aunque escriba que ha puesto «33/33»: así bajó a 38 t/s en Sequoia (23-dic). La línea que lo dice es `CUDA0 model buffer size`: 4861 MiB con este modelo entero en la tarjeta.

**Puesto al día (24-dic).** Con el commit `b13705` sigue compilando sin cambiar ninguna línea y con las mismas órdenes. Su paquete (`llama-completion` y `llama-bench`) se compila así en el Mac de GitHub, sin OpenSSL y con las opciones que lo hacen servir en cualquier procesador con AVX2 (las de [Ollama](#ollama), más abajo). En la RTX 5050, el paquete generó con Qwen3.5-9B Q4_K_M a 54,6 t/s (25-dic, una corrida; la primera vez, 15,9, mientras el driver compilaba los núcleos). No consta con qué orden ni con cuántas capas en la tarjeta. Ese paquete se compiló con la herramienta del 24-dic, la de la [coma flotante](#coma-flotante) nueva; `test-backend-ops` no va en el paquete y con ese commit no se ha pasado. Con `b4db4ebf`, recompilado con esa herramienta, sí: 24 832 de 24 832 ([comparación](#comparar-dos-compilaciones-en-la-tarjeta)).

**Ruta manual**, la primera que se validó, anterior a `xnvg-cuda` ([`tools/cuda-llama.sh`](../tools/cuda-llama.sh)):

```sh
tools/cuda-llama.sh deps && tools/cuda-llama.sh build && tools/cuda-llama.sh run ~/Downloads/MODELO.gguf
```

- `deps` descarga, con SHA-256 o commit fijo: LLVM 19.1.7, CMake 3.31.8, llama.cpp (`b4db4ebf`) y las cabeceras y librerías CUDA 12.9.
- `build` crea las `.dylib` y el árbol, añade tres líneas a `ggml/src/ggml-cuda/CMakeLists.txt` (las opciones de `nvcc` por las de clang) y pasa a CMake los flags de [«Qué hace por dentro»](#qué-hace-por-dentro). Sigue con la traducción antigua de `-use_fast_math` ([coma flotante](#coma-flotante)).
- `run`, `ops` (compara cada operación GPU con CPU) y `chat` usan la GPU. La primera ejecución tarda unos 3,5 min (el JIT de NVIDIA compila el PTX; luego va a la caché).
- Para Qwen: sin `--jinja` (con su plantilla cae con `out_of_range` en el 2.º mensaje). Las opciones para que quepan todas las capas: [arriba](#que-quepan-todas-las-capas).

### PolyStrata (`strata-poly`)

Fork [TheFormidable/PolyStrata](https://github.com/TheFormidable/PolyStrata), rama [`experimental/macos-intel-cuda-739e18e`](https://github.com/TheFormidable/PolyStrata/tree/experimental/macos-intel-cuda-739e18e); la primera versión del puerto (22-dic) quedó en `experimental/macos-intel-cuda`. Los guiones que se nombran aquí son de ese fork, no de este repositorio, y todo está en su [`docs/MAC_INTEL_CUDA.md`](https://github.com/TheFormidable/PolyStrata/blob/experimental/macos-intel-cuda-739e18e/docs/MAC_INTEL_CUDA.md).

```sh
cd ~/xnu-nvg && tools/cuda-llama.sh deps && tools/cuda-llama.sh build   # el toolkit, como se hizo en el Mac
cd /ruta/a/polystrata && ./tools/macos_cuda_build.sh                      # guion del fork: deja engine/build-cuda/strata-poly
./tools/macos_cuda_ask.sh "tu pregunta"                                   # guion del fork: pregunta en la GPU
```

Se compiló con su propio guion, que pone a mano los flags comunes. Además hizo falta:

- [`tools/macos_cuda_clang.sh`](https://github.com/TheFormidable/PolyStrata/blob/experimental/macos-intel-cuda-739e18e/tools/macos_cuda_clang.sh) como compilador: traduce las dos opciones de `nvcc` que pasa su CMake (`--extended-lambda`, `-use_fast_math`).
- [`tools/macos_cuda_compat.h`](https://github.com/TheFormidable/PolyStrata/blob/experimental/macos-intel-cuda-739e18e/tools/macos_cuda_compat.h), incluido a la fuerza, sin tocar los kernels:
  - `__shared__ alignas(16) T x[]`: clang lo rechaza y `nvcc` lo acepta. Se escribe como `__attribute__((aligned(N)))`.
  - `__ldcs`, `__ldcg`, `__stcs`: el SDK solo los declara para `nvcc`. Quedan como lecturas y escrituras normales.
- El kernel TMA de `prefill_q8_gemm.cu` pide PTX 8.6 y clang 19 escribe 8.5: `STRATA_CUDA_NO_TMA` toma la ruta sin TMA.
- `-DSTRATA_POLY_MINIMAL_UPSTREAM=ON`.

Estado en la RTX 5050 con la primera versión (22-dic): Qwen3.5-9B Q4_K_M da los mismos tokens que llama.cpp (16 contra CPU, 48 contra GPU), 0 Xid, 50,29 ± 0,03 t/s frente a 54,52 ± 0,06 de llama.cpp. De 466 pruebas CUDA, 248 necesitan la tarjeta y se han corrido 60: 50 pasan, 8 se omiten y 2 fallan (`gemm_w16_parity`, `prefill_fused_iq_test_q2n`, causa sin determinar).

**Puesto al día (24-dic).** La rama de arriba es la del puerto mezclada con la versión del autor de ese día (`739e18e9`). Compila con el mismo guion, en el Mac de pruebas y en el de GitHub; allí hace falta Xcode 26, porque el código usa `std::jthread` y la biblioteca de C++ del Xcode 16 no lo trae. En la RTX 5050, lo compilado en el Mac generó con Qwen3.5-9B a 43,7 t/s (25-dic, 24 tokens, una corrida). Es una medida muy corta y de otra versión: no dice que vaya más lento que el 22-dic (50,29 t/s, con 128 tokens y cinco corridas). El [paquete publicado](https://github.com/TheFormidable/PolyStrata/releases/tag/mac-intel-0.1) generó después en la misma tarjeta a 49,3 t/s con ese modelo (una prueba corta; no constan los tokens, las capas ni cuántas corridas). Las pruebas CUDA no se han vuelto a pasar con esta versión. Esta versión no tiene app: el proyecto original la retiró.

### Strata original (motor `strata`, forma `q4_lite`, para Qwen4)

Fork [TheFormidable/Strata](https://github.com/TheFormidable/Strata), rama [`mac-intel-cuda-64056e7d`](https://github.com/TheFormidable/Strata/tree/mac-intel-cuda-64056e7d) (Strata 0.2.42); la primera versión (Strata 0.2.39, 22-dic) quedó en la rama `experimental/macos-intel-strata` del fork de PolyStrata. Misma receta que PolyStrata, con los guiones de este fork.

- Motor: los mismos flags, compilador y cabecera que PolyStrata, con `-DSTRATA_GEOMETRY=q4_lite`.
- Único cambio de código del motor: [`engine/src/core/pinned.cu`](https://github.com/TheFormidable/Strata/blob/mac-intel-cuda-64056e7d/engine/src/core/pinned.cu) incluía `linux/mman.h` y pedía *huge pages*; en macOS usa `mmap` normal.

Estado en la RTX 5050 con la primera versión (22-dic, una sola corrida; la comparación está en el [`docs/MAC_INTEL_CUDA.md`](https://github.com/TheFormidable/PolyStrata/blob/experimental/macos-intel-cuda-739e18e/docs/MAC_INTEL_CUDA.md) del fork de PolyStrata): con Qwen4-35B-A3B IQ2_XXS, que no cabe en los 8 GB, genera a 36–43 t/s y `strata-poly` a 60–63, sin Xid. La primera carga tardó unos 6 minutos, casi todo compilando los kernels (PTX) una vez. Los tokens no se compararon con una referencia de CPU.

**Puesto al día (24-dic).** La rama de arriba lleva la versión del autor de ese día (`64056e7d`) con los cambios para Mac Intel: 20 archivos distintos de los del original.

- El motor: solo `engine/src/core/pinned.cu`, como antes.
- Compilar: [`tools/macos_cuda_build.sh`](https://github.com/TheFormidable/Strata/blob/mac-intel-cuda-64056e7d/tools/macos_cuda_build.sh), `macos_cuda_clang.sh` y `macos_cuda_compat.h`. En el Mac de GitHub hace falta Xcode 26, como con PolyStrata.
- Reconocer un Mac Intel con una tarjeta NVIDIA, que para el instalador y el panel de Strata no existía: `terminal/setup.py`, `terminal/strata_control/`, `terminal/tools/strata_mcp.py`, `app/host/server/hardware.mjs` y [`tools/nvidia_smi_mac.py`](https://github.com/TheFormidable/Strata/blob/mac-intel-cuda-64056e7d/tools/nvidia_smi_mac.py). Este último contesta lo que la app le pregunta a `nvidia-smi`, que en macOS no hay, con la NVML de NVIDIA.
- La app: `app/desktop/scripts/stage-macos-intel.sh`, [`tools/macos_intel_app.sh`](https://github.com/TheFormidable/Strata/blob/mac-intel-cuda-64056e7d/tools/macos_intel_app.sh), [`tools/install_app.sh`](https://github.com/TheFormidable/Strata/blob/mac-intel-cuda-64056e7d/tools/install_app.sh) y el workflow `intel-app.yml`.

En la RTX 5050, lo compilado en el Mac generó con Qwen4-35B a 52,8 t/s (25-dic, 32 tokens, una corrida). El [paquete publicado](https://github.com/TheFormidable/Strata/releases/tag/mac-intel-0.1) dio después de 43 a 45 t/s con el mismo modelo (dos corridas, con el Mac con poca carga) y de 28 a 39 con el Mac cargado. No consta lo que dio en esas mismas corridas lo compilado en el Mac.

Strata y PolyStrata compilan con su propio guion, que llama a clang directamente: no pasan por `nvg-cuda-clang++` y siguen con la traducción antigua de `-use_fast_math` ([coma flotante](#coma-flotante)).

### Las apps de escritorio

- **Strata** (Tauri, x86_64), en la rama `mac-intel-cuda-64056e7d` del fork. Un comando del fork la compila (`macos_intel_app.sh`); su estado está en [`app/desktop/MAC_INTEL.md`](https://github.com/TheFormidable/Strata/blob/mac-intel-cuda-64056e7d/app/desktop/MAC_INTEL.md). El workflow `intel-app.yml` del fork la compila también en el Mac de GitHub y deja `intel-app.tar.gz`, que su `install_app.sh` instala con `PREBUILT=intel-app.tar.gz` sin pedir Node ni Rust; si falta el toolkit, lo prepara con `xnvg-cuda setup`. Desde el 25-dic ese guion baja además el motor ya compilado de la [*Release* del fork](https://github.com/TheFormidable/Strata/releases/tag/mac-intel-0.1) y comprueba su suma SHA-256; si no puede bajarlo, o con `ENGINES=none`, lo compila. Con la versión anterior (rama `experimental/macos-intel-strata` de PolyStrata, Strata 0.2.39), el 23-dic cargó Qwen4-35B en la RTX 5050 y chateó. Con la del 24-dic: compila en el Mac y **abre**. Generar texto desde ella, e `install_app.sh` con el fichero ya compilado o bajando el motor: **no verificado**.
- **Ollama**: su app oficial, compilada solo para Intel y con nuestro CUDA dentro (los pasos del [`scripts/build_darwin.sh`](https://github.com/TheFormidable/ollama/blob/mac-intel-cuda/scripts/build_darwin.sh) de Ollama para una sola arquitectura, firmada sin identidad). Va en `Ollama-app-macos-x86_64.tar.gz`, con `instalar-ollama-app.command`, que la deja en la carpeta Aplicaciones del usuario; al abrirla, la app pide moverse a Aplicaciones. El programa `ollama` que lleva dentro genera en la tarjeta ([Ollama](#ollama)). La app abierta, con su servidor: **no verificado**.
- **PolyStrata**: la versión del 24-dic no tiene app. La anterior es la app Strata en la rama `experimental/macos-intel-app`: carga el modelo y chatea por su API; con clics, sin probar.

### Ollama

Compila sin cambiar ninguna línea (etiqueta `v0.40.25`), pero así **no usa una RTX 50**. Ollama compara la arquitectura de la tarjeta (12.0) con la lista de arquitecturas para las que se compiló su servidor (aquí, sm_90) y, si no está, sigue solo con el procesador (leído en su código: «skipping CUDA device — compute capability not in compiled architectures»). El fork [TheFormidable/ollama](https://github.com/TheFormidable/ollama), rama [`mac-intel-cuda`](https://github.com/TheFormidable/ollama/tree/mac-intel-cuda), es esa etiqueta más una línea en [`discover/llama_server.go`](https://github.com/TheFormidable/ollama/blob/mac-intel-cuda/discover/llama_server.go): admite una tarjeta más nueva que el código sm_90, porque el driver compila ese código para ella.

Se compila con la forma sencilla y en dos pasos: su servidor, que es un proyecto CMake (`llama/server`, que descarga su propio llama.cpp), y el programa `ollama`, que es Go:

```sh
git clone --depth 1 --branch mac-intel-cuda https://github.com/TheFormidable/ollama && cd ollama
~/xnu-nvg/tools/xnvg-cuda cmake -S llama/server -B build-server -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=ON \
  -DGGML_BACKEND_DL=OFF -DGGML_CUDA=ON -DGGML_METAL=OFF -DGGML_OPENMP=OFF -DCMAKE_CUDA_ARCHITECTURES=90 \
  -DGGML_NATIVE=OFF -DGGML_AVX=ON -DGGML_AVX2=ON -DGGML_FMA=ON -DGGML_F16C=ON -DGGML_BMI2=ON
~/xnu-nvg/tools/xnvg-cuda cmake --build build-server --target llama-server llama-quantize -j 8
CGO_ENABLED=1 go build -trimpath -ldflags "-s -w -X github.com/ollama/ollama/version.Version=0.40.25" -o ollama .
```

La última línea de flags (`-DGGML_NATIVE=OFF` y las de AVX) hace que lo compilado sirva en cualquier procesador con AVX2 y no solo en el que compila. Así lo compila [`motores-actualizar.yml`](../.github/workflows/motores-actualizar.yml) en el Mac de GitHub (54 min con la app de escritorio, que se hace en el mismo trabajo).

En la RTX 5050, el `ollama` del paquete generó con Qwen3.5-9B Q4_K_M, con las 33 capas en la tarjeta, a 54,7 t/s (25-dic, segunda pasada, una corrida): se arrancó `ollama serve` en un puerto libre y se le importó el mismo archivo GGUF. El 23-dic, con el paquete anterior, 53,8 t/s. La app de escritorio abierta: **no verificado** ([las apps](#las-apps-de-escritorio)).

### Basalt (experimental)

[Basalt](https://github.com/jesdga95/basalt) (licencia MIT) es un motor hecho solo para las tarjetas de la serie RTX 50 (sm_120). Su autor lo publica para Linux y Windows, con CUDA 13; no tiene versión para macOS. Aquí se portó primero su código del 22-dic-2026 (commit `f570e79`, algo posterior a la versión 0.11.0) y después el del 24-dic (`354283a`), con dos de sus modelos: Qwen4-35B-A3B (`qwen4exp`), que es el que se ha ejecutado, y `gemma4`, que solo se ha compilado. Es el único motor de esta guía que no se puede compilar para sm_90: necesita el [código propio para la serie RTX 50](#código-propio-para-la-serie-rtx-50-sm_120), con clang 23.1.7.

El código portado está en un fork: la rama [`macos-intel-354283a`](https://github.com/TheFormidable/basalt/tree/macos-intel-354283a) lleva la versión del 24-dic, que es la que se compila y se reparte, y [`macos-intel`](https://github.com/TheFormidable/basalt/tree/macos-intel), la primera (6 commits sobre `f570e79`). **El caso entero** (cómo se adaptó paso a paso, qué falló y por qué, cómo se midió y qué enseña para portar otro motor) está en [BASALT.md](BASALT.md). Aquí va el resumen.

**Puesto al día (24 y 25-dic).** La rama nueva lleva el puerto sobre la versión del autor del 24-dic (`354283a`): 52 archivos distintos de los del original. Las pruebas detalladas de más abajo, y las de [BASALT.md](BASALT.md), se hicieron con la primera versión. Para la nueva hicieron falta cuatro arreglos más, todos pequeños:

| Arreglo | Por qué |
| --- | --- |
| `mincore` con otro tipo de puntero (`char*`) | Así la declara macOS |
| Sin `linux/ioprio.h` | macOS no tiene esa cabecera ni la llamada que se usa con ella |
| La memoria del proceso | La versión nueva quitó un campo que la parte de macOS seguía rellenando; la memoria comprimida de macOS se cuenta como intercambiada |
| Una lectura escrita en PTX donde `nvcc` usa `__nv_atomic_load_n` | clang no tiene esa función (lo mismo que pasó con `__nv_atomic_fetch_add`) |

Se compila en el Mac de GitHub (clang 23.1.7, sm_120, Xcode 26; 38 min con la preparación) con las órdenes de abajo y sale como paquete: `basalt`, `basalt-bench` y los perfiles de expertos de `data/profiles`, que el motor necesita y encuentra solo (para Qwen4-35B, `qwen4exp-40x256.prof`). En la RTX 5050 (25-dic) el motor del [paquete publicado](https://github.com/TheFormidable/basalt/releases/tag/mac-intel-0.1) generó con Qwen4-35B-A3B en NVFP4 a 52,4 t/s en la primera petición y a 74,1 en la segunda, a través del servidor del código de la rama (`--kv int8 --vram-reserve-mib 700 --max-context 8192`). Un paquete anterior, que salió sin los perfiles, había cargado ese modelo (20 GiB en 20,6 s) y dado 50,3 y 80,1 pasándole uno con `--expert-profile`. Una corrida de cada uno, sin errores de la tarjeta. Lo que corrió salió de la rama tal como está publicada, y compilado con la herramienta del 24-dic. **No verificado** con esta versión: `basalt-bench`, las pruebas de núcleos y la comparación con los otros motores.

**Estado (24-dic-2026): compila y genera en la RTX 5050, con su borrador acertando, en el modo servidor (el que usa `basalt-bench`).** Sigue siendo experimental: quedan cosas abiertas, las velocidades son de un solo equipo y el puerto no se ha propuesto al autor de Basalt. Se apunta aquí porque enseña qué pide un motor escrito para sm_120.

Así se compila (la primera versión tardó en el Mac unos 32 min con 4 trabajos; la del 24-dic, 38 min en el Mac de GitHub, con la preparación):

```sh
NVG_TOOLKIT_NO_EXTRAS=1 NVG_CUDA_LLVM=23.1.7 ~/xnu-nvg/tools/xnvg-cuda setup
git clone -b macos-intel-354283a https://github.com/TheFormidable/basalt && cd basalt   # el puerto, sobre el commit 354283a
~/xnu-nvg/tools/xnvg-cuda cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_CUDA_ARCHITECTURES=120 \
  -DBASALT_MODELS="qwen4exp;gemma4" -DBASALT_PYTHON_ENV=OFF -DCMAKE_CUDA_FLAGS=-DNVG_CUDA_CLUSTER_DIMS_AT_LAUNCH
~/xnu-nvg/tools/xnvg-cuda cmake --build build --target basalt basalt-bench -j 4      # los deja en bin/
```

La última opción de `cmake` (`-DCMAKE_CUDA_FLAGS=...`) hace falta desde que `xnvg-cuda` para los núcleos con `__cluster_dims__`. Es una promesa de que la forma de cada grupo se da al lanzar, y en esta rama solo es verdad para estos dos modelos. Sin ella, los tres archivos de Basalt que tienen esos núcleos paran con el aviso (comprobado en la nube, en Linux y con clang 23.1.7, con la primera versión). El paquete de la versión del 24-dic se compiló así, desde la rama tal como está publicada, y es lo que corrió en la tarjeta; lo que se ejecutó de la primera versión se había compilado antes de ese cambio de la herramienta. Con `-DBUILD_TESTING=ON` se compilan además sus pruebas.

Qué hubo que cambiar en la primera versión (51 archivos en su rama, contando su página de documentación; la del 24-dic añade los cuatro arreglos de arriba; el orden en que salió cada cosa, con su mensaje de error, está en [BASALT.md](BASALT.md#cómo-se-adaptó-paso-a-paso)):

| Cambio | Por qué |
| --- | --- |
| clang 23.1.7 y `-DCMAKE_CUDA_ARCHITECTURES=120` | Basalt usa grupos de bloques (`cooperative_groups::this_cluster`) y otras cosas de sm_120. Con clang 20.1.7 no compila: para él esos grupos no existen |
| La forma del grupo, dada al lanzar, en sus 6 núcleos con `__cluster_dims__` (3 archivos) | clang no lleva esa orden al código de tarjeta ([diferencias](#diferencias-entre-nvcc-y-clang)). Sin esto, uno de los núcleos daba Xid 13 |
| Una capa para macOS en `src/platform/` (unas 300 líneas: procesador, memoria, archivos, procesos, librerías dinámicas, memoria compartida) | Basalt solo trae las de Linux y Windows |
| CMake: el runtime de CUDA compartido (`CUDA::cudart`), sin la comprobación de `nvcc --version`, la ruta de cuBLAS (`rpath`) y una prueba menos | Nuestro árbol no trae el runtime estático, el compilador es clang, y esa prueba pide la opción `--wrap` del enlazador de GNU |
| `cudaMemcpyBatchAsync` y `cudaGraphAddNode` con la firma de CUDA 12, tras `#if CUDART_VERSION >= 13000` | Basalt está escrito para CUDA 13 y nuestro toolkit es el 12.9. De CUDA 13 no hizo falta nada más: al arrancar dice `CUDA driver 13.5 / runtime 12.9` |
| PTX escrito a mano: `%%globaltimer` en vez de `%globaltimer`, la instrucción `atom` en vez de `__nv_atomic_fetch_add`, y operandos `constexpr` pasados a variables normales | Diferencias de clang con `nvcc` ([más abajo](#diferencias-entre-nvcc-y-clang)) |
| C++: un sustituto de `std::atomic<std::shared_ptr>`, `std::atomic_ref` sobre un dato `const`, `std::min` y `std::max` con el tipo escrito, y `strtod` | La biblioteca de C++ de macOS (libc++) no es la de GCC |
| Una prueba, `gqa_attn_parity` | Sus resultados guardados dependen del orden en que la biblioteca de GCC saca los números al azar |

Lo que se vio en la RTX 5050 con la primera versión (23-dic, driver 620.85.02, una corrida de cada cosa):

- **Compila entero.** `basalt` (267 MB) y `basalt-bench` llevan 136 módulos de PTX 8.8: 116 para sm_120 y 20 para sm_120a.
- **Su capa de macOS pasa sus ocho pruebas** (`platform_*_test`), que no usan la tarjeta.
- **Reconoce el equipo.** `basalt-bench --hardware` termina bien: RTX 5050 en PCIe 3.0 x8, 6,7 GB/s de la memoria a la tarjeta.
- **De las nueve pruebas de núcleos que se lanzaron, seis terminan bien** (`hc8`, `dense_ops`, `row_norm`, `logprobs`, `i8p_head` y `mid_chain`), ya con la forma del grupo dada al lanzar. Ningún Xid. Compilando Basalt con `-Xarch_device -ffp-contract=on` pasa una séptima, `gdn_seg_split`.
- **Escribe texto con un modelo que no cabe en la tarjeta.** Con Qwen4-35B-A3B en NVFP4 (un archivo de 34,4 GB; la tarjeta tiene 8 GB y el motor deja entre 14 y 15 GiB del modelo en la RAM), a la pregunta «Explain how a B-tree differs from an LSM tree…» respondió 160 tokens cada vez, en los dos modos probados y en las dos corridas hechas (antes y después del arreglo de los grupos de bloques). La primera se leyó entera y era correcta; de la segunda se leyó el comienzo de cada respuesta y tiene sentido. Ningún Xid.
- **En modo servidor el borrador acierta.** Basalt saca su velocidad de adelantar varios tokens con un modelo pequeño (el «borrador») y comprobarlos de una vez. Su programa de medida, `basalt-bench`, arranca `basalt --serve` y le pasa tres pruebas. Con ese mismo modelo, `basalt` ya recompilado con el arreglo de los grupos, 16 384 tokens de contexto y dos repeticiones (`-r 2`):

  | Prueba | Tokens por segundo | Aciertos del borrador |
  | --- | --- | --- |
  | Conversación (`conv`) | 60 ± 11 | 58,7 % |
  | JSON con estructura (`struct`) | 159 ± 6 | 93,2 % |
  | Prosa (`prose`) | 68 ± 2 | 50,0 % |

  Ningún Xid. Es una primera medida, no una cifra definitiva: una sola corrida del programa, sin comparar con Linux. Con los otros motores, en el mismo equipo, se comparó después: [más abajo](#basalt-strata-y-polystrata-con-el-mismo-modelo). Y `basalt-bench` no guarda lo que el motor escribe, así que ese texto no se ha leído.
- **Cargar el modelo ya no cuelga el escritorio.** Basalt fija en la RAM unos 15 GiB. En la primera corrida eso bloqueó WindowServer unos 40 s y macOS cerró la sesión: era un fallo de nuestro driver, arreglado en el commit `8e806771`. Con los módulos del kernel que llevan ese arreglo, el modelo se cargó en los tres pasos de la prueba (las dos respuestas y la medida) sin ningún informe de fallo de WindowServer, y el primer token llegó a los 15 y 13 s (antes, a los 19 y 78 s). Durante la medida la RAM libre bajó de unos 20 GiB a 7,1 GiB. El guion de prueba pide 19 GiB de RAM libres y 5,5 GiB libres en la tarjeta.

Lo que falla o falta (visto con la primera versión; con la del 24-dic no se ha vuelto a mirar):

- **La orden de un solo uso no sirve para medir.** `basalt --tokens-file … --greedy`, sin `--serve`, salió a 22 y 20 tokens por segundo, con 1 acierto del borrador de 159 y 1 de 1090. No es cosa del puerto. En el código de Basalt (`src/models/qwen4exp/load/decode.cpp`) esa orden solo conecta uno de sus borradores, el MTP. El motor elige antes el otro, `dflash2`, cuando el modelo lo trae, y ese solo está conectado en el modo servidor: las propuestas se quedan a cero. Para medir o usar Basalt hay que ir por `basalt-bench` o por su servidor.
- **La misma pregunta no da siempre el mismo texto.** Con la orden de un solo uso sale un texto con `--spec 2` y otro con la ventana normal. Y tres peticiones iguales al servidor, con temperatura 0, dan el mismo JSON las tres veces pero tres conversaciones y tres prosas distintas. Les pasa también a Strata y a PolyStrata, y a Basalt compilado con otra opción de coma flotante: no es cosa del puerto. La documentación de Basalt lo explica (el motor mueve piezas del modelo entre la tarjeta y el procesador, que redondean distinto) y dice cómo fijarlo para comparar. Sin comprobar aquí: [BASALT.md](BASALT.md#la-misma-pregunta-da-textos-distintos).
- **De las tres pruebas de núcleos que no daban el resultado exacto, dos ya lo dan.** `dec_gdn`, `gqa_attn` y `gdn_seg_split` comparan bit a bit, y fallaban por diferencias de redondeo (en `gdn_seg_split`, como mucho 1,3 × 10⁻⁷ del valor mayor): clang juntaba multiplicaciones y sumas en sitios distintos que `nvcc` ([coma flotante](#coma-flotante)). Con la herramienta del 24-dic, que las junta donde `nvcc`, y sin ninguna opción, `gdn_seg_split` y `dec_gdn` pasan sin ninguna diferencia en la RTX 5050 (24-dic; antes fallaban 30 casos y salían 145 líneas de diferencias). `gqa_attn` sigue fallando: compara con unas huellas guardadas, que son los bits del `nvcc` de su autor, y con otro compilador no pueden coincidir (leído en su código; en lo que se miró de su salida no hay otro fallo). Ese día solo se lanzaron esas tres pruebas. Basalt entero compilado así es el paquete de la versión del 24-dic, que genera (arriba); con `--fmad=false` compila pero no se ha ejecutado. Detalle: [BASALT.md](BASALT.md#coma-flotante-lo-que-enseñó-basalt).
- **Sin probar:** `basalt serve`, que arranca el servidor con el entorno de Python del propio Basalt (aquí apagado con `-DBASALT_PYTHON_ENV=OFF`; para la comparación de abajo el servidor se arrancó a mano, con `python -m serve.server` y un Python 3.12), usar ese servidor desde otros programas, y los demás modelos (los de `mistral5`, `inkling2` y `deepseek41` tienen núcleos con grupos que el arreglo no toca).
- **El puerto no se ha propuesto al autor de Basalt.** Está publicado solo en el fork; la página [`docs/macos.md`](https://github.com/TheFormidable/basalt/blob/macos-intel-354283a/docs/macos.md) de la rama lista cada archivo cambiado (está escrita para la primera versión).

### Basalt, Strata y PolyStrata con el mismo modelo

El 23-dic-2026 se midieron los tres motores en la RTX 5050 (driver 620.85.02, 32 GB de RAM) con el mismo modelo, Qwen4-35B-A3B, y las mismas tres preguntas: una de conversación, una que pide JSON con estructura y una de prosa. Cada respuesta, de 512 tokens, con temperatura 0 y contexto de 8192 tokens. Cada motor se arrancó con su propio servidor, y los tres recibieron las mismas peticiones (hablan la misma API). Cada cifra es la mediana de tres corridas, tras una de calentamiento, en tokens por segundo contados desde el primer token:

| Motor | Conversación | JSON | Prosa | Carga del modelo | RAM libre al empezar y en el peor momento |
| --- | --- | --- | --- | --- | --- |
| Basalt, con su borrador (`dflash2`) | 82,5 | 157 | 81,7 | 31 s | 20,3 y 4,5 GiB |
| Strata, con su modelo de borrador (MTP) | 59,6 | 68,6 | 59,6 | 21 s | 16,0 y 8,1 GiB |
| PolyStrata, sin modelo de borrador | 64,6 | 51,6 | 65,7 | 26 s | 19,2 y 12,9 GiB |
| Strata, sin modelo de borrador | 48,9 | 62,5 | 54,7 | 18 s | 16,4 y 7,8 GiB |

Ningún Xid. Los cuatro usaron entre 5,2 y 5,5 GiB de la tarjeta. La tabla es la del informe de la prueba, contrastada con las corridas de los registros de cada motor en lo que estos enseñan. El método, con las tres preguntas y la forma de contar, está en [BASALT.md](BASALT.md#cómo-se-midió).

No es una comparación limpia. Hay que leerla con estos límites:

- **No es el mismo archivo de modelo.** Basalt usa el suyo en NVFP4 (34,4 GB). Strata y PolyStrata usan uno más comprimido, IQ2_XXS (archivos de 11 a 12 GB). Comprimir menos suele dar mejores respuestas y pide más memoria; aquí no se ha medido la calidad de las respuestas.
- **La memoria.** Basalt fue el que menos RAM libre dejó: 4,5 GiB. Al cargar avisó de que lo que necesita (19,8 GiB) no cabía entre la tarjeta y la RAM libres (19,6 GiB), y dejó 26 piezas del modelo (sus «expertos») para leerlas del disco. Además cada motor empezó con una cantidad distinta de RAM libre.
- **«Sin modelo de borrador» no es «sin adelantar».** Strata y PolyStrata adelantan tokens por su cuenta cuando el texto se repite, aunque no tengan cargado un modelo de borrador: en la pregunta de JSON acertaron 624 de 1030 y 719 de 1785. A Basalt no se le puede apagar el suyo con este modelo, y PolyStrata no tenía ninguno descargado.
- **Cómo se cuenta.** El tiempo hasta el primer token queda fuera de esas cifras: de 0,2 a 0,4 s en todos, salvo 0,9 s en Basalt con JSON. Contándolo, como hace Basalt en su propio registro, su JSON sale a unos 123 tokens por segundo, no a 157.
- **Ajustes distintos.** Basalt deja libres 700 MiB de la tarjeta y los otros 512 MiB; PolyStrata guarda el contexto en otro formato (`q8_0`; los demás, `int8`).
- **Dispersión.** PolyStrata con JSON dio 64, 51 y 52 en sus tres corridas.
- **No son las cifras de `basalt-bench`** de [más arriba](#basalt-experimental) (60, 159 y 68). Las preguntas son las mismas, pero `basalt-bench` responde a la conversación y a la prosa con temperatura 0,6 y 1200 tokens, usa otro contexto y cuenta de otra forma.
- **Las respuestas no se repiten.** Las tres respuestas a la pregunta de JSON salieron iguales en los cuatro casos; las de conversación y prosa, distintas en los cuatro, aun con temperatura 0 ([por qué](BASALT.md#la-misma-pregunta-da-textos-distintos)). Cada velocidad es, pues, de tres textos que no son idénticos.
- Los tres motores se compilaron antes del cambio de [coma flotante](#coma-flotante) de la herramienta.

### Con la forma sencilla

llama.cpp y Ollama compilan así sin cambios (Ollama, para usar una RTX 50, con la línea de su rama), y Basalt con los cambios de la suya. PolyStrata y Strata no se han compilado todavía con `xnvg-cuda cmake`: su guion usa el árbol que monta `setup`, pero con su propio compilador y sus flags. Con `xnvg-cuda cmake` sobrarían `macos_cuda_clang.sh` y esos flags. La cabecera `macos_cuda_compat.h` seguiría haciendo falta (`-DCMAKE_CUDA_FLAGS="-include .../macos_cuda_compat.h"`), porque arregla código del motor, no del toolkit.

## Repartir lo compilado

Lo compilado busca las librerías CUDA en la carpeta `build/` del xnu-nvg con el que se compiló (ruta absoluta), así que tal cual solo arranca en ese Mac. Las librerías de NVIDIA no se reparten: cada usuario las descarga de NVIDIA con `xnvg-cuda setup`.

[`tools/motores/empaquetar.sh`](../tools/motores/empaquetar.sh) hace un paquete reubicable (`.tar.gz`):

```sh
XNVG_REF=$(git -C ~/xnu-nvg rev-parse HEAD) ~/xnu-nvg/tools/motores/empaquetar.sh mi-motor salida "Texto del LEEME" \
  build/bin/mi-motor build/bin/lib*.dylib LICENSE=LICENSE
```

- Cambia las rutas de búsqueda de cada binario por `@loader_path` y `@loader_path/../cuda`, y lo firma.
- Falla si queda una dependencia fuera del paquete o una librería de NVIDIA dentro.
- Añade `instalar.command`: en el Mac de cada usuario clona xnu-nvg en ese commit, ejecuta `xnvg-cuda setup` y enlaza `cuda` a su `build/`.

### Paquetes ya compilados

Los paquetes de los cinco motores se hacen en dos pasos, los dos en un Mac Intel de GitHub, sin tarjeta:

1. [`motores-actualizar.yml`](../.github/workflows/motores-actualizar.yml), de este repositorio, compila cada motor en el commit que fija su cabecera, con `tools/xnvg-cuda` (`macos-15-intel`, para macOS 15.0 o posterior), lo empaqueta con `empaquetar.sh` y deja los paquetes como artefactos de la corrida. Con llama.cpp, Strata y PolyStrata comprueba además que el paquete arranca fuera de su árbol de compilación. [`motores.yml`](../.github/workflows/motores.yml) es lo mismo con las versiones anteriores.
2. En cada fork, la rama `paquete-mac` tiene un workflow que baja ese artefacto y lo sube, con un `SHA256SUMS`, a la *Release* `mac-intel-0.1` del fork. De Basalt el artefacto trae solo los programas: su workflow los empaqueta con el mismo `empaquetar.sh` y les añade los perfiles de `data/profiles` de la rama. Las cinco se subieron como borrador y se publicaron a la vez el 25-dic, como versión previa (*pre-release*).

| Motor y su *Release* | Fichero | Qué trae | Compilado con |
| --- | --- | --- | --- |
| [llama.cpp](https://github.com/TheFormidable/llama.cpp/releases/tag/mac-intel-0.1) | `llama.cpp-macos-x86_64.tar.gz` | `llama-completion` y `llama-bench` | clang 19.1.7, sm_90 |
| [Ollama](https://github.com/TheFormidable/ollama/releases/tag/mac-intel-0.1) | `Ollama-app-macos-x86_64.tar.gz` e `instalar-ollama-app.command` | La app de escritorio, con `ollama` y su servidor dentro | clang 19.1.7, sm_90 |
| [Strata](https://github.com/TheFormidable/Strata/releases/tag/mac-intel-0.1) | `strata-macos-x86_64.tar.gz`; aparte, `intel-app.tar.gz` y su `.sha256` | El motor `strata` (forma `q4_lite`, para Qwen4); aparte, la app | clang 19.1.7, sm_90, Xcode 26 |
| [PolyStrata](https://github.com/TheFormidable/PolyStrata/releases/tag/mac-intel-0.1) | `strata-poly-macos-x86_64.tar.gz` | El motor `strata-poly` | clang 19.1.7, sm_90, Xcode 26 |
| [Basalt](https://github.com/TheFormidable/basalt/releases/tag/mac-intel-0.1) | `basalt-macos-x86_64.tar.gz` | `basalt`, `basalt-bench` y `data/profiles`. Su servidor es Python y va en el código de la rama | clang 23.1.7, sm_120, Xcode 26 |

Ninguno lleva librerías de NVIDIA ni modelos. Cada *Release* lleva además un `SHA256SUMS`, para comprobar lo descargado.

**Requisitos:** macOS 15 en un procesador x86-64 con AVX2, el driver xnu-nvg instalado con memoria unificada (UVM), las Command Line Tools de Xcode y una tarjeta de la serie RTX 50. El código sm_90 de los cuatro primeros lo compila el driver, al cargarlo, para una tarjeta más nueva; una RTX 30 o 40 no lo ejecuta.

**Instalar un paquete de motor** (llama.cpp, Strata, PolyStrata, Basalt):

1. Bajarlo de su *Release* y descomprimirlo.
2. Ejecutar una vez `./instalar.command`. Clona xnu-nvg, descarga LLVM y las librerías CUDA de NVIDIA (varios GB; unos 13 GB en disco) y deja junto a `bin` un enlace `cuda`. Al hacerlo se aceptan las licencias de NVIDIA.
3. Usar los programas de `bin/`. Por ejemplo, `bin/llama-completion -m MODELO.gguf -ngl 99 -p "Hola"`. La primera ejecución tarda varios minutos: el driver compila los núcleos.

Lo que cambia en cada uno:

- **Ollama:** los dos ficheros en la misma carpeta y `./instalar-ollama-app.command`.
- **La app de Strata:** el [`tools/install_app.sh`](https://github.com/TheFormidable/Strata/blob/mac-intel-cuda-64056e7d/tools/install_app.sh) de su rama, con `PREBUILT=` y la ruta o la dirección de `intel-app.tar.gz`, que ha de tener su `.sha256` al lado. Baja además el motor de la *Release*.
- **Basalt:** el servidor se arranca desde el código de la rama, con un Python 3.12 que tenga sus paquetes: `python -m serve.server --engine-bin RUTA/bin/basalt ...` ([`docs/macos.md`](https://github.com/TheFormidable/basalt/blob/macos-intel-354283a/docs/macos.md) de la rama).
- **`strata`** solo acepta identificadores de tokens y no crea los paquetes de modelo (*packs*): los prepara la app Strata.

Qué se ha visto de cada paquete, y qué no, está [arriba](#los-cinco-motores-de-un-vistazo-25-dic-2026). Las corridas del Mac de GitHub: 51664217660 (llama.cpp, Strata, PolyStrata y la app de Ollama) y 51697222601 (Basalt), de este repositorio.

## Qué hace por dentro

Esto es lo que ponen `bin/nvg-cuda-clang++` y `toolchain.cmake`. A mano, para los `.cu`:

```sh
S=~/xnu-nvg/vendor-local/cuda-sdk; LLVM=~/xnu-nvg/vendor-local/cuda-build/LLVM-19.1.7-macOS-X64; sdk=$(xcrun --sdk macosx --show-sdk-path)
CUDA_FLAGS="--cuda-path=$S --cuda-gpu-arch=sm_90 -Wno-unknown-cuda-version -D_ALLOW_UNSUPPORTED_LIBCPP -D__CUDA_ARCH_LIST__=900 \
 -Xclang -target-sdk-version=12.5 -include $S/nvg-compat/nvg_cuda_clang_fix.h -isysroot $sdk -nostdinc++ \
 -isystem $S/nvg-compat -isystem $LLVM/lib/clang/19/include/cuda_wrappers -isystem $sdk/usr/include/c++/v1"
```

Y con CMake:

```sh
-DCMAKE_CUDA_COMPILER=$LLVM/bin/clang++ -DCUDAToolkit_ROOT=$S -DCMAKE_CUDA_FLAGS="$CUDA_FLAGS" -DCMAKE_CUDA_ARCHITECTURES=90 \
-DCMAKE_CUDA_RUNTIME_LIBRARY=Shared -DCMAKE_SHARED_LIBRARY_SONAME_CUDA_FLAG=-Wl,-install_name,@rpath/ \
-DCMAKE_SHARED_LINKER_FLAGS=-Wl,-no_fixup_chains -DCMAKE_BUILD_RPATH=<repo>/build
```

Por qué cada cosa:

| Síntoma o causa | Arreglo |
| --- | --- |
| No existe `nvcc` en macOS | clang de LLVM (el de Apple no tiene NVPTX) con `-x cuda`; `bin/ptxas` y `bin/fatbinary` del árbol llaman a las librerías de NVIDIA |
| clang 19 no escribe código para tarjetas posteriores a sm_90 | `--cuda-gpu-arch=sm_90`: el driver compila ese PTX para la tarjeta al cargarlo (no es un binario sm_120 nativo). Con clang 20.1.7 sí se escribe sm_120: ver [Arquitectura de la tarjeta](#arquitectura-de-la-tarjeta) |
| clang 20 y posteriores no guardan el PTX junto al binario, y clang 23 pasa a enlazar el código de tarjeta con `nvlink`, que no existe en macOS | `--no-offload-new-driver`, y se quita el `--offload-link` que CMake 4 añade al enlazar |
| clang rechaza libc++ | `-D_ALLOW_UNSUPPORTED_LIBCPP` |
| Con `-isysroot`, clang toma la versión del SDK de macOS como versión de CUDA y usa la API de lanzamiento antigua | `-Xclang -target-sdk-version=12.5` |
| `__signbitd` declarado dos veces (SDK de macOS y clang) | `-isystem $S/nvg-compat` (nuestro `math.h`) |
| `-nostdinc++` quita los envoltorios CUDA | `-isystem .../clang/19/include/cuda_wrappers` |
| El código de host elige rutas según la arquitectura y no la ve | `-D__CUDA_ARCH_LIST__=900` (lo define `nvcc`) |
| Xid 13 «Illegal Instruction Parameter» en `__reduce_*_sync` | clang < 21 invierte valor y máscara: `-include nvg_cuda_clang_fix.h` |
| Un núcleo declarado con `__cluster_dims__` se lanzaría con grupos de un bloque: clang no lleva esa orden al código de tarjeta | La misma cabecera lo convierte en un error al compilar. La forma del grupo se da al lanzar: ver [«En el código»](#diferencias-entre-nvcc-y-clang) |
| CMake elige el runtime estático, que no tenemos | `-DCMAKE_CUDA_RUNTIME_LIBRARY=Shared` |
| Una librería de `.cu` queda apuntada por su ruta de compilación | `-DCMAKE_SHARED_LIBRARY_SONAME_CUDA_FLAG=-Wl,-install_name,@rpath/` |
| El `ld` de Apple se cae al enlazar objetos CUDA | `-Wl,-no_fixup_chains` |
| La librería no se encuentra al ejecutar | rpath a `<repo>/build`, donde están de verdad las `.dylib` (no mover esa carpeta) |

## Diferencias entre `nvcc` y clang

Opciones de `nvcc`, y qué hace con ellas el compilador del árbol:

| Opción de `nvcc` | Aquí |
| --- | --- |
| `-use_fast_math` | Lo que hace con ella el compilador de NVIDIA, y solo en el código de tarjeta: denormales a cero, división y raíz cuadrada aproximadas, y la versión rápida de once funciones de precisión simple (seno, coseno, tangente, tangente hiperbólica, exponenciales, logaritmos y potencia). **No** es el `-ffast-math` de clang, que además reordena sumas ([coma flotante](#coma-flotante)) |
| `--fmad=false` | `-Xarch_device -ffp-contract=off`: ninguna multiplicación se junta con una suma si el código no lo escribe. Sin ella, o con `--fmad=true`, se juntan donde las junta `nvcc` ([coma flotante](#coma-flotante)). Si hay varias, cuenta la última, como en `nvcc` |
| `--extended-lambda`, `--expt-relaxed-constexpr` | No hacen falta: clang siempre los admite |
| `-arch=sm_NN`, `--gpu-architecture`, `-gencode arch=...,code=...` | `--cuda-gpu-arch=sm_NN`, y define `__CUDA_ARCH_LIST__` (ver [Arquitectura de la tarjeta](#arquitectura-de-la-tarjeta)) |
| `-Xcompiler a,b`, `-Xlinker a,b` | Van al compilador y al enlazador |
| `--std c++17`, `-x cu`, `-G`, `-Werror all-warnings` | `-std=c++17`, `-x cuda`, `-g --cuda-noopt-device-debug`, `-Werror`. Con `-G`, como en `nvcc`, ninguna multiplicación se junta con una suma |
| `-ccbin`, `-lineinfo`, `--diag-suppress`, `--threads`, `-compress-mode`, `-Wno-deprecated-gpu-targets`, `-rdc=false` | Se ignoran |
| `-rdc=true`, `-dc`, `-dlink` (código de dispositivo reubicable) | Error que nombra la opción: necesitan `nvlink`, que no existe para macOS |
| Otra exclusiva de `nvcc` (`--ftz`, `--prec-div`, `-Xptxas`...) | Llega a clang, que la rechaza por su nombre |

### Coma flotante

El 23-dic-2026 se comparó, núcleo a núcleo y en Linux, el código de tarjeta que escribe el compilador de NVIDIA (NVRTC 12.9, el mismo de `nvcc`) con el que escribe clang. Salieron tres diferencias en los cálculos con decimales. La herramienta iguala ya las tres. La tercera, desde el 24-dic: ese día se comparó con el propio `nvcc` (12.9.86) y hasta el código máquina.

- **`-use_fast_math` no es `-ffast-math`.** El de NVIDIA pone los números denormales a cero y usa la división, la raíz cuadrada y las funciones aproximadas. **Nunca reordena sumas ni cancela términos.** El `-ffast-math` de clang sí: una suma compensada (Kahan) se queda en una suma normal, y `(a + b) - b` en `a`. Hasta ese día la herramienta traducía una opción por la otra. Ahora pide lo mismo que NVIDIA (`-fcuda-flush-denormals-to-zero`, `-fcuda-approx-transcendentals`, `-nvptx-prec-divf32=0` y `-nvptx-prec-sqrtf32=0`), y en los núcleos de prueba salen las mismas operaciones en el mismo orden. (Una división entre 4, 8, 16... clang la escribe como multiplicación por el inverso, que es exacta, y `nvcc` como división aproximada; en el núcleo de prueba el código máquina sale igual.) La forma antigua (`tools/cuda-llama.sh`, que modifica el CMake de llama.cpp) sigue pasando `-ffast-math`. Con esa opción NVIDIA cambia además once funciones de precisión simple por su versión rápida, que está en su biblioteca (libdevice): `sinf`, `cosf`, `sincosf`, `tanf`, `tanhf`, `expf`, `exp10f`, `logf`, `log2f`, `log10f` y `powf`. Las de precisión doble no cambian. clang solo conoce cinco; desde el 24-dic la herramienta le da las otras seis. `expf`, `exp10f`, `log10f`, `powf` y `tanf` pasan de entre 10 y 92 operaciones a 2 o 3, las mismas que escribe NVIDIA, y `tanhf` pasa de 18 a una sola, una instrucción de la tarjeta (`tanh.approx`, de sm_75 en adelante; en una tarjeta anterior sigue la exacta, también como hace NVIDIA). Son menos exactas y no atienden los casos especiales, que es lo que pide la opción: `powf` es `2^(y · log2 x)` y con base negativa da NaN, igual que con `nvcc`. La `tanhf` rápida de NVIDIA solo la sabe compilar clang 22 o posterior; con uno anterior (aquí, el 19.1.7 y el 20.1.7) esa instrucción la escribe nuestra cabecera `nvg_cuda_clang_fix.h`, y el compilador de PTX de NVIDIA la acepta.
- **La raíz cuadrada, sin `-use_fast_math`.** NVIDIA usa la exacta (`sqrt.rn`). clang usa la aproximada (`sqrt.approx`), porque no le dice a la biblioteca de NVIDIA (libdevice) cuál quiere. A clang 21 y posteriores (aquí, el 23.1.7) la herramienta se lo dice, y sale la exacta. Con el 19.1.7 y el 20.1.7 no hay forma: ahí `sqrtf` puede dar el último bit distinto que con `nvcc`.
- **Multiplicar y sumar en una sola operación (FMA).** Juntas se redondean una vez en lugar de dos, así que el último bit del resultado depende de dónde se junten. NVIDIA lo decide en dos pasos. Primero su compilador: escribe la operación junta solo para un producto que no hace otra cosa que sumarse, y como mucho cuatro veces (`a * b + c`, también si el producto se calculó en una sentencia anterior). Lo demás lo deja como multiplicación y suma sueltas, sin fijarles el redondeo: una resta (`a * b - c`, `c - a * b`), un producto que además se guarda o entra en otra cuenta, o uno que se suma cinco veces. Después su ensamblador, el programa que convierte ese texto en el código de la tarjeta, junta por su cuenta lo que quedó suelto y le conviene: la resta sí; el producto que además se guarda, no. Se ve leyendo el código final con `nvdisasm`, el desensamblador de NVIDIA. clang, por defecto (`-ffp-contract=fast`), escribía él la operación junta en todos los sitios que podía y no dejaba nada al ensamblador. Desde el 24-dic la herramienta le pide la misma regla que sigue el compilador de NVIDIA, que la parte de LLVM que escribe código para tarjetas NVIDIA trae desde 2014: `-Xarch_device -ffp-contract=off -mllvm -nvptx-fma-level=1`. Con ella clang 19.1.7, 20.1.7 y 23.1.7 escriben lo que escribe `nvcc`, con el redondeo fijado o sin fijar en los mismos sitios, y el ensamblador decide igual: [las cifras](#las-fusiones-medidas). Con `--fmad=false`, y con `-G`, nada se junta, como en `nvcc`: cada operación sale con su redondeo fijado y el ensamblador la respeta. Si el programa le dice al propio clang cómo juntar (`-ffp-contract=...`) o le pide su `-ffast-math`, la herramienta no añade nada. **Esto no garantiza los mismos bits que `nvcc` en un motor entero.** La regla mira la forma que cada compilador le ha dado al código (cuántas vueltas de un bucle despliega, si un `if` queda como salto o como selección), y esa forma no es la misma. Dos casos vistos en llama.cpp. La regla, en los dos compiladores, solo mira dentro de un tramo de código sin saltos: un producto calculado antes de un `if` y sumado después queda suelto, y lo junta o no el ensamblador (en las pruebas pequeñas lo junta; en una suma de los núcleos de atención de llama.cpp, no). Y con `-use_fast_math`, `nvcc` deja una división entre 2, 4, 8... como división, mientras clang la convierte en una multiplicación, que es exacta: en `a * b + c / 2` clang ve dos productos y puede juntar el de la división (en las pruebas lo hizo), y `nvcc` junta `a * b`. Si tu motor exige el mismo resultado bit a bit entre dos núcleos, o frente a una referencia hecha con otro compilador, la opción segura sigue siendo `--fmad=false`. Qué pasó con cada opción en las pruebas de Basalt: [BASALT.md](BASALT.md#coma-flotante-lo-que-enseñó-basalt).

Lo comprueba `native/cuda/tools/test_fast_math.sh` con el clang del árbol. Pasa en Linux con el 19.1.7, el 20.1.7 y el 23.1.7. En el Mac de GitHub pasa con los tres, también con las funciones rápidas y con el cambio de las fusiones del 24-dic. Con `gpu` detrás (`bash native/cuda/tools/test_fast_math.sh gpu`) se lo pregunta además a la tarjeta: un programa hace las mismas cuentas en la tarjeta y en la CPU (una raíz cuadrada, una división, `a * b + c`, `a * b - c`, un producto que además se guarda, otro demasiado pequeño para un número normal y una suma compensada) y cuenta los resultados que no coinciden bit a bit. Desde el 24-dic calcula también en la tarjeta las seis funciones rápidas y cuenta los resultados que se apartan de la función más de una milésima (tienen que ser cero), con el error mayor de cada una.

**Validado en la RTX 5050** (23-dic, driver 620.85.02, una corrida, ningún Xid): ese programa se compiló y se ejecutó con la herramienta de antes del cambio y con la de después, sobre 1 048 576 valores y 16 384 sumas compensadas.

| Qué se cuenta | Herramienta de antes | Herramienta de ahora |
| --- | --- | --- |
| Con `-use_fast_math`: sumas compensadas que dan lo mismo que en la CPU | 4033 de 16 384 (las demás salen como una suma normal) | 16 384 de 16 384 |
| Con `-use_fast_math`: productos diminutos que quedan a cero | Ninguno | Los 1 048 576 |
| Con `-use_fast_math`: divisiones distintas de las de la CPU (es lo que pide la opción) | 295 675 | 295 675 |
| Sin `-use_fast_math`, clang 23.1.7: raíces cuadradas distintas de las de la CPU | 177 971 | 0 |
| Sin `-use_fast_math`, clang 19.1.7: raíces cuadradas distintas de las de la CPU | 177 971 | 177 971 (con ese clang no hay forma) |
| `--fmad=false` | No compila (`unknown argument`) | Compila, y los 1 048 576 `a * b + c` dan lo mismo que la multiplicación y la suma por separado |

Con la herramienta de ahora la prueba pasa entera con los dos compiladores (27 comprobaciones con el 19.1.7 y 28 con el 23.1.7), y el ejemplo de la guía también pasa en la tarjeta con el árbol montado de nuevo.

**Las funciones rápidas y las fusiones, en la RTX 5050** (24-dic, otro arranque, una corrida con cada clang, ningún Xid). Primero se repitió la prueba con la herramienta del 23-dic: 27 comprobaciones y las mismas cifras de la tabla. Después, con la del 24-dic, pasa entera: 58 comprobaciones con clang 19.1.7 y 60 con el 23.1.7. Sobre los mismos 1 048 576 valores, y con las mismas cifras con los dos:

| Qué se cuenta | Sin opción | `-use_fast_math` | `--fmad=false` |
| --- | --- | --- | --- |
| `a * b + c` da lo mismo que la operación junta | Los 1 048 576 | Los 1 048 576 | 786 455 (los que dan lo mismo de las dos formas) |
| `a * b - c` da lo mismo que la operación junta | Los 1 048 576 | Los 1 048 576 | 786 179 (los que dan lo mismo de las dos formas) |
| Un producto que además se guarda: su suma da lo mismo que sin juntar | Los 1 048 576 | Los 1 048 576 | Los 1 048 576 |
| `exp`, `exp10`, `log10`, `pow`, `tan` y `tanh`: resultados a más de una milésima de la función | 0 | 0 | 0 |
| Error mayor de `exp`, `exp10` y `log10` | 1,4e-7, 1,5e-7 y 1,4e-7 | 2,5e-7, 3,0e-7 y 1,4e-7 | Como sin opción |
| Error mayor de `pow`, `tan` y `tanh` | 7,2e-8, 2,2e-7 y 1,1e-7 | 1,9e-6, 6,2e-7 y 7,8e-6 | Como sin opción |

El error es relativo, o absoluto donde la función vale menos de 1. Con `-use_fast_math` las seis son de verdad las rápidas: en todas cambia cuántos resultados coinciden con el valor exacto redondeado (en `tanh` bajan de 887 334 a 48 004; en `log10` suben de 705 705 a 733 185), y el error sigue muy por debajo de la milésima. La `tanh` rápida llega por dos caminos (con clang 19 y 20 la escribe la herramienta; desde clang 22 la trae la librería de NVIDIA) y da lo mismo por los dos. Con `--fmad=false`, la suma y la resta dan lo mismo que la multiplicación y la suma por separado en los 1 048 576 valores. Con clang 23.1.7, además, la raíz cuadrada sin opción vuelve a salir igual que la de la CPU, como el 23-dic.

**Validado en la tarjeta con un motor entero (25-dic):** llama.cpp `b4db4ebf`, sin modificar, recompilado con la traducción nueva, las funciones rápidas y el cambio de las fusiones, pasa `test-backend-ops` entero (24 832 de 24 832) y genera a la misma velocidad que el compilado con la traducción anterior ([la comparación](#comparar-dos-compilaciones-en-la-tarjeta)). Compilados así, además, llama.cpp `b13705` y Basalt `354283a` generan texto (25-dic, una corrida de cada uno, [arriba](#los-cinco-motores-de-un-vistazo-25-dic-2026)), y de tres pruebas de núcleos de Basalt lanzadas el 24-dic, dos que fallaban pasan sin ninguna diferencia ([Basalt](#basalt-experimental)). **No verificado:** que el texto que escribe un motor compilado así sea el que escribiría compilado con `nvcc`; el llama.cpp de antes y el nuevo escriben textos distintos. Strata y PolyStrata siguen con la traducción anterior, la de su propio guion. Tampoco se ha lanzado en la tarjeta la prueba del 24-dic con clang 20.1.7, que no está en ese Mac; sin tarjeta pasa, y ahí comprueba que escribe las mismas operaciones.

Lo que sí está comparado, sin tarjeta, es el código de tarjeta de llama.cpp entero con las dos traducciones (24-dic, en Linux, clang 23.1.7 para sm_120a: sus 172 archivos CUDA, 7381 núcleos). Compilan todos con las dos, y cambian 152:

| En todo llama.cpp | Traducción de antes | Traducción de ahora |
| --- | --- | --- |
| Sumas, restas, multiplicaciones y divisiones que ponen los denormales a cero | Ninguna | Todas |
| Multiplicar y sumar en una sola operación (`fma.rn`) | 626 673 | 676 369 |
| Multiplicaciones sueltas | 369 705 | 302 932 |
| Divisiones aproximadas e inversos aproximados | 10 796 y 12 847 | 30 401 y 7985 |
| Raíces e inversos de raíz aproximados; `sin`, `cos`, `log2` y `exp2` aproximados | 123 y 157; 144, 141, 151 y 45 928 | Los mismos |

Las diferencias son las que se buscaban: antes clang reagrupaba las cuentas (varias divisiones por un mismo número pasaban a ser un inverso y multiplicaciones) y ahora las deja como están escritas.

Con las seis funciones rápidas se repitió la comparación (mismo llama.cpp y mismo clang, la traducción de ahora sin ellas y con ellas). Compilan los 172 y cambian 76:

| En todo llama.cpp | Sin las seis funciones rápidas | Con ellas |
| --- | --- | --- |
| Operaciones en total | 8 850 612 | 8 376 055 |
| Operaciones de coma flotante | 2 409 221 | 2 027 788 |
| `expf` exactas (10 operaciones cada una; con la rápida, 2) | 38 934 | Ninguna |
| `tanhf` como instrucción de la tarjeta (`tanh.approx`; la exacta son 18 operaciones) | Ninguna | 6966 |
| Logaritmos aproximados (`lg2.approx`: los de `powf` y `log10f` rápidas) | 151 | 636 |

`expf` y `tanhf` están en los núcleos de atención y en los de multiplicar matrices cuantizadas, así que podía notarse en la velocidad y en el último decimal de los resultados. Medido en la tarjeta el 25-dic con [`tools/llama-comparar.sh`](../tools/llama-comparar.sh), que compara dos compilaciones del mismo llama.cpp: la velocidad no cambia y el texto sí ([resultado](#comparar-dos-compilaciones-en-la-tarjeta)).

#### Las fusiones, medidas

Comparado el 24-dic en Linux, sin tarjeta, con el `nvcc` de NVIDIA (12.9.86). Un núcleo cuenta como igual si tiene las mismas operaciones de coma flotante, con el mismo redondeo fijado o sin fijar. Donde dice código máquina, lo comparado son las instrucciones finales, leídas con `nvdisasm`. Basalt y llama.cpp, con clang 23.1.7.

| Frente a `nvcc` | Herramienta de antes | Herramienta de ahora |
| --- | --- | --- |
| 85 núcleos de prueba, en código máquina para sm_120 (clang 23.1.7): distintos | 21 | 6 |
| Los 32 núcleos del 23-dic, en código máquina: distintos | 3 para sm_120 y 2 para sm_90 | 1 para sm_120 y ninguno para sm_90 |
| Basalt, sus archivos de GDN y de atención, para sm_120 (161 núcleos): iguales | 15 | 53 |
| llama.cpp entero, para sm_120a y con `-use_fast_math` (7381 núcleos): iguales | 3972 | 4113 |
| llama.cpp entero, en código máquina: iguales | 3525 | 3576 |

- Los 6 que quedan de los 85 son bucles de longitud variable: NVIDIA despliega 4 vueltas y clang 8. La fórmula de cada vuelta y el orden son los mismos. Con clang 19.1.7 y 20.1.7 hay uno más, el de la raíz cuadrada.
- El que queda de los 32 es un `if` que elige qué sumar. El compilador que `nvcc` usa para la serie RTX 50, que no es el que usa para las anteriores, lo deja como salto, con el producto a un lado y la suma al otro, y no los junta. clang lo convierte en una selección y los junta.
- En Basalt, 114 de los 161 núcleos se acercan a lo que escribe `nvcc` y ninguno se aleja. Los que no llegan a iguales es por la forma del código: `nvcc` despliega más los bucles (en un núcleo, 811 operaciones juntas donde clang tiene 523).
- En llama.cpp pasan a ser iguales 141 núcleos y ninguno deja de serlo. En código máquina ganan 83, casi todos de la codificación de posiciones (`rope`, 72), y pierden 32. En 6959 de los 7381 el código máquina es el mismo que con la herramienta de antes.
- Los 32 que pierden son los cargadores de pesos `iq2_s` e `iq2_xs`, que calculan `ls * d + d / 2` con `-use_fast_math`: es el caso de la división de arriba. El resultado es el mismo bit a bit, porque ahí los dos productos son exactos: comprobado en la CPU con todos los valores posibles, algo más de un millón.
- En los núcleos de atención de `fattn-vec`, que no eran iguales antes ni lo son ahora, está el otro caso de arriba. La suma `KQ_sum * escala + valor` aparece dos veces por núcleo. `nvcc` la escribe sin saltos y junta las dos. clang deja un salto en medio de una de ellas: la herramienta ya no la junta y el ensamblador tampoco. Con clang 20.1.7 era así también antes. Con clang 23.1.7 la herramienta de antes sí la juntaba, porque LLVM trae desde la 22 un paso que junta a través de los saltos y solo actúa con el modo de antes.
- Se midió además pedirle a clang `-ffp-contract=on` con la misma regla, que junta lo escrito en una misma expresión sin mirar los saltos. En el caso de la división sale como `nvcc`, pero falla en otros que ahora salen bien: de 6 núcleos de prueba con dos productos sumados, sin `-use_fast_math`, salen 3 distintos de `nvcc` donde ahora no hay ninguno. Se queda como está.
- De las funciones matemáticas exactas, `powf` y `tgammaf` salían con dos y una fusiones más que con `nvcc`. Ya no.
- El ensamblador del árbol es el del driver (`bin/ptxas` lo llama), no el de `nvcc`. Con el texto de `nvcc` da las mismas instrucciones que el de `nvcc` en 84 de los 85 núcleos y en los 32. El que cambia es una división entre 3, que la versión del driver resuelve de otra manera.

**En la tarjeta** (RTX 5050, 24-dic, clang 19.1.7 y 23.1.7) la sonda (`test_fast_math.sh gpu`) lo confirma en lo que mide: `a * b + c` y `a * b - c` salen juntas, y un producto que además se guarda sale sin juntar, en los 1 048 576 valores (la tabla está en [coma flotante](#coma-flotante)). Un motor entero compilado con la regla, llama.cpp, pasa su prueba de operaciones y genera ([comparación](#comparar-dos-compilaciones-en-la-tarjeta)); que dé los mismos bits que con `nvcc`, **no verificado**. Lo demás del apartado se hizo en la nube: el `nvcc` y el `nvdisasm` son los de NVIDIA para Linux (canal `nvidia` de conda), y lo desensamblado son núcleos compilados aquí (los de prueba y los de llama.cpp), no las librerías de NVIDIA.

En el código:

- `__shared__ alignas(N)`: escribirlo como `__attribute__((aligned(N)))`.
- `__ldcs`, `__ldcg`, `__stcs` y otros intrínsecos que el SDK solo declara para `nvcc`: definirlos o evitarlos.
- `__cluster_dims__(x, y, z)` en un núcleo (grupos de bloques, de sm_90 en adelante): **no compila**, y el mensaje dice por qué. clang no lleva esa orden al código de tarjeta: el 19 y el 20 no la conocen, y el 23.1.7 la acepta y no escribe nada, sin avisar. El núcleo se lanzaría con grupos de un bloque. La forma del grupo se da al lanzar, y se dice con `-DNVG_CUDA_CLUSTER_DIMS_AT_LAUNCH` al compilar (la declaración queda entonces como está):

  ```cpp
  cudaLaunchAttribute at[1];
  at[0].id = cudaLaunchAttributeClusterDimension;
  at[0].val.clusterDim.x = 2; at[0].val.clusterDim.y = 1; at[0].val.clusterDim.z = 1;
  cudaLaunchConfig_t cfg = {};
  cfg.gridDim = grid; cfg.blockDim = block; cfg.attrs = at; cfg.numAttrs = 1;
  cudaLaunchKernelEx(&cfg, nucleo, argumentos...);
  ```

  Lo comprueba `native/cuda/tools/test_cluster_dims.sh` con el clang del árbol. En la RTX 5050 (23-dic, una corrida, clang 23.1.7) se ha visto funcionar con dos núcleos de [Basalt](#basalt-experimental): uno que sin la forma del grupo daba Xid 13 pasa así su prueba contra la referencia, y el otro termina bien. Ningún Xid. No es una validación completa: otras tres pruebas suyas no daban el resultado exacto, por las fusiones de [coma flotante](#coma-flotante); con la herramienta del 24-dic, dos ya lo dan. Los grupos piden además clang 23.1.7: con el 20.1.7, `cooperative_groups::this_cluster` no existe.
- PTX escrito a mano (`asm`): un `%` que no marca un operando se escribe `%%` (`%%globaltimer`). `nvcc` acepta `%globaltimer`; clang no.
- `__nv_atomic_fetch_add` y los demás `__nv_atomic_*` solo existen en `nvcc`. Basalt lo sustituyó por la instrucción de PTX, escrita a mano: `asm volatile("atom.acq_rel.gpu.global.add.s32 %0, [%1], %2;" : "=r"(antes) : "l"(puntero), "r"(1) : "memory")`.
- Un operando de `asm` que sea una variable local `constexpr`: clang 23.1.7 puede rechazarlo («reference to local variable … declared in enclosing function»). Con una variable normal compila. Visto al compilar Basalt; en un ejemplo pequeño no se ha reproducido.
- PTX: clang 19 escribe la versión 8.5. Lo que pida 8.6 o instrucciones de Blackwell (TMA, FP4) necesita una ruta alternativa, o el clang 20.1.7 (PTX 8.7, sm_120a): ver [Arquitectura de la tarjeta](#arquitectura-de-la-tarjeta).
- CMake dice `Detecting CUDA compiler ABI info - failed`. Es lo esperado y no afecta: esa prueba enlaza el runtime estático de NVIDIA, que no tenemos.
- clang avisa más que `nvcc`. En llama.cpp salen miles de `-Wpass-failed` (un `#pragma unroll` que no puede aplicar); son avisos, no errores.
- Si el compilador de PTX de NVIDIA no arranca, `xnvg-cuda` lo dice antes de llamar a CMake y enseña el motivo.

## Cosas que un motor hecho para Linux da por hecho

- `/proc`, `/sys` y `/dev/nvidia*` en el programa: en macOS no existen (dentro de las librerías de NVIDIA los atendemos nosotros).
- `linux/mman.h`, *huge pages* y otras cabeceras de Linux en el código de host.
- `-lrt`, `-ldl`, nombres `.so`, `LD_LIBRARY_PATH`: en macOS son `.dylib` y rpath.
- C++20 reciente de la biblioteca estándar: depende de las Command Line Tools. PolyStrata usa `std::jthread` y con las de Xcode 16.4 no compila (`no type named 'jthread' in namespace 'std'`, visto en el Mac de GitHub); [`motores.yml`](../.github/workflows/motores.yml) elige por eso Xcode 26 para PolyStrata y Strata, y con él compilan.
- `fork` sin `exec`, memoria compartida SysV o red dentro de las librerías de NVIDIA: se rechazan.
- Un motor distribuido solo como binario de Linux (wheels de PyTorch, contenedores) **no** funciona: hay que compilarlo.

## Probar en GPU

Con `xnvg-cuda gpu` delante, una orden espera su turno (una prueba de GPU cada vez), se para si no termina a tiempo (30 minutos, o `-t SEGUNDOS`) y falla si la tarjeta dio un error (Xid) mientras corría. En este orden:

```sh
~/xnu-nvg/tools/xnvg-cuda test gpu                                          # 1. el ejemplo: un kernel comprobado por CPU
~/xnu-nvg/tools/xnvg-cuda gpu build/bin/test-backend-ops test -b CUDA0      # 2. tu motor contra la CPU (esta es la de llama.cpp)
~/xnu-nvg/tools/xnvg-cuda gpu -t 900 build/bin/llama-completion -m MODELO.gguf -c 2048 -n 96 -no-cnv -p "Hola"   # 3. un modelo real
```

Si una falla con un Xid, parar: no repetirla sin saber por qué.

- La memoria de la tarjeta es una sola para todos los programas. Si otro tiene un modelo cargado, estas pruebas se quedan sin ella y acaban con `CUDA error: out of memory`: no es un fallo del driver. `~/xnu-nvg/tools/nvg-smi` enseña la memoria usada y la total.
- La salida de error de tu programa lleva líneas `NVG_...` de nuestro cargador, varias por cada reserva de memoria en la tarjeta. Son trazas, no errores.

Para repetir esta guía entera de una vez, en una carpeta propia (`~/xnu-nvg-work/guia-motores`) y con un informe al final, está [`tools/probar-guia-cuda.sh`](../tools/probar-guia-cuda.sh): clona, prepara, compila el ejemplo y llama.cpp sin modificar y, con `gpu`, lanza esas tres órdenes (el modelo, con `MODELO=ruta.gguf`; si no, el primer `.gguf` de `~/Downloads`), apuntando antes de cada una la memoria libre de la tarjeta. Tarda más de una hora:

```sh
nohup ~/xnu-nvg/tools/probar-guia-cuda.sh gpu > /dev/null 2>&1 &
tail -f ~/xnu-nvg-work/guia-motores/resultado/estado.txt        # acaba en "FIN todo" o en "FIN" y lo que falló
```

### Comparar dos compilaciones en la tarjeta

Cuando cambia cómo se compila CUDA aquí (otro clang, sm_120a en vez de sm_90, o un cambio de la herramienta), [`tools/llama-comparar.sh`](../tools/llama-comparar.sh) compara la compilación de antes con la nueva, las dos del mismo llama.cpp y en la carpeta de la guía:

```sh
~/xnu-nvg-work/guia-motores/xnu-nvg/tools/llama-comparar.sh build build-nueva
```

- `build` es la de antes: tiene que estar compilada, y no se toca. `build-nueva` se compila con el árbol tal como está ahora si le falta algo (opciones de más, en `CMAKE_B`: por ejemplo `CMAKE_B=-DCMAKE_CUDA_ARCHITECTURES=120`).
- En la tarjeta: `test-backend-ops` de la nueva y después el modelo tres veces con cada una, alternándolas y con las mismas capas en la tarjeta (`CAPAS`, 30 si no se dice), para que la velocidad sea comparable.
- El resumen (`comparar-build-build-nueva/resumen.txt`, sin rutas) dice qué código de tarjeta lleva cada una, las velocidades con su mediana, las capas que de verdad se cargaron, la memoria libre antes de cada corrida y si las dos escriben el mismo texto. Acaba en una línea `RESULTADO`.
- Si la tarjeta apunta un error (Xid), no se le manda nada más.

El guion tiene pruebas sin tarjeta (`tools/test_xnvg_cuda.sh`).

**En la RTX 5050 (25-dic, driver 620.85.02).** llama.cpp `b4db4ebf`, sin modificar y para sm_90 (clang 19.1.7), compilado con la traducción anterior de `-use_fast_math` (`build`) y recompilado con la herramienta del 24-dic (`build-ff`, 22 min con 2 trabajos). El modelo es Qwen3.5-9B Q4_K_M, con 30 de sus 33 capas en la tarjeta; cada corrida, la misma pregunta, 96 tokens y temperatura 0.

| | Con la traducción anterior | Con la herramienta del 24-dic |
| --- | --- | --- |
| `test-backend-ops` | 24 832 de 24 832 | 24 832 de 24 832 |
| Tokens por segundo, tres corridas alternadas | 35,45, 35,50 y 35,49 | 35,50, 35,52 y 35,46 |
| Mediana | 35,49 | 35,50 |
| Texto | El mismo las tres veces | El mismo las tres veces, y distinto del otro |

- **La velocidad no cambia** con este modelo y estas capas.
- **El texto sí.** Los dos responden bien a la pregunta y se separan en la segunda palabra de la respuesta: «A GPU (Graphics Processing Unit) is…» frente a «A Graphics Processing Unit (GPU) is…». Con temperatura 0 el modelo escribe siempre la palabra más probable, y cuando dos están casi empatadas basta una diferencia en los últimos decimales para que gane la otra. Es lo que cabe esperar cuando cambian los redondeos ([coma flotante](#coma-flotante)), y lo mismo pasó entre el código sm_90 y el sm_120a ([arriba](#código-propio-para-la-serie-rtx-50-sm_120)). **No verificado:** que la causa sea esa, porque no se midieron las probabilidades, y cuál de los dos textos escribiría llama.cpp compilado con `nvcc`.
- Ningún Xid durante la comparación. En una corrida de cada lado la memoria libre apuntada antes fue de 1083 MiB en vez de 6261: otro motor tenía un modelo cargado en ese momento. La lectura se hace antes de esperar el turno de la tarjeta, y esas corridas cargaron las mismas 30 capas y dieron la misma velocidad.
- **Repetida en otro arranque** (reinicio28, 25-dic, con las mismas dos compilaciones): 35,40, 35,44 y 35,42 t/s con la traducción anterior y 35,45, 35,56 y 35,53 con la herramienta del 24-dic (medianas 35,42 y 35,53); `test-backend-ops` de la nueva, 24 832 de 24 832; cada una repite su texto y los dos textos siguen siendo distintos. Otra vez una lectura de memoria libre baja en cada lado (978 MiB), con las mismas 30 capas y la misma velocidad.
- Son dos comparaciones, en dos arranques, con un modelo. Otros modelos, y las 33 capas en la tarjeta: sin medir.

## Quick start (English)

CUDA on an Intel Mac (NVIDIA card through xnu-nvg). NVIDIA ships no `nvcc` for macOS: the compiler is LLVM clang 19.1.7 against a CUDA 12.9 toolkit tree whose libraries are NVIDIA's unmodified Linux ones behind our `.dylib` files.

```sh
git clone --branch claude/nvga-24H241 https://github.com/TheFormidable/xnu-nvg.git ~/xnu-nvg
~/xnu-nvg/tools/xnvg-cuda setup                      # once: about 5 GB to download, 16 GB on disk, no sudo, no GPU use
cd your-engine
~/xnu-nvg/tools/xnvg-cuda cmake -B build             # your usual cmake options; no source or CMakeLists changes
~/xnu-nvg/tools/xnvg-cuda cmake --build build -j 8
```

- Building needs an Intel Mac with macOS 15 and Apple's Command Line Tools, no NVIDIA card and no driver: GitHub's `macos-15-intel` runner works. Running needs xnu-nvg and the card.
- Memory: llama.cpp with `-ngl 99 -fit off -ub 256 -c 2048` puts all 33 layers of Qwen3.5-9B Q4_K_M on the card if about 5450 MiB of it are free (53 tokens/s); with less, put `GGML_CUDA_ENABLE_UNIFIED_MEMORY=1` in front (same speed). Without those options it keeps 1024 MiB free and leaves part of the model on the CPU (38 tokens/s).
- Makefiles that call `nvcc`: `eval "$(~/xnu-nvg/tools/xnvg-cuda env)"`, then `make`.
- Device code is built as `sm_90` PTX and JIT-compiled by the driver for the card. For cards older than the RTX 50 series pass `-DCMAKE_CUDA_ARCHITECTURES=75` (untested). `NVG_CUDA_LLVM=20.1.7` (or `23.1.7`) at setup brings a clang that writes `sm_120`: `-DCMAKE_CUDA_ARCHITECTURES=120` then packs native code for the RTX 50 series (the example and unmodified llama.cpp built this way with clang 23.1.7 run on the RTX 5050 as native sm_120 code with `CUDA_DISABLE_PTX_JIT=1`: `test-backend-ops` 24832/24832, and the first evaluation takes 0.12 s instead of the 62 s the driver needs to compile the `sm_90` kernels with an empty cache; code built with clang 20.1.7 has not been run on the card). Relocatable device code (`-rdc=true`) is not available.
- What you build looks for the CUDA libraries in that xnu-nvg checkout's `build/`: see `tools/motores/empaquetar.sh` to ship it.
- Prebuilt Intel Mac packages of the five engines are in the `mac-intel-0.1` pre-release of each fork: see [Paquetes ya compilados](#paquetes-ya-compilados).
- Status: the example project and unmodified llama.cpp build this way on a GitHub Mac and on the RTX 5050 Mac, and there they **run on the card**: the example matches the CPU, llama.cpp's `test-backend-ops` passes 24,832 of 24,832 (seven runs over seven boots, 22 to 25 Dec, and once more on macOS 26.7.5, 31 Dec) and Qwen3.5-9B Q4_K_M generates at 38 to 40 tokens/s with 31 of 33 layers on the card, and at 53 to 54 with all of them, on macOS 15 and on macOS 26.7.5. Five engines run this way or with small changes kept in forks (llama.cpp, Ollama, Strata, PolyStrata, Basalt): see the table at the top. Not validated: any card other than the RTX 5050. `tools/cuda-llama.sh` is the older route, with the same flags by hand.
