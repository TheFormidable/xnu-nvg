# Usar CUDA en tu motor o tu app, en un Mac Intel

Para quien hace o compila un motor de inferencia, una app o cualquier programa que use una tarjeta NVIDIA. No hace falta conocer este proyecto.

**La idea:** en un Mac con xnu-nvg, CUDA está donde está en Linux: `/usr/local/cuda`, con `nvcc` y `nvidia-smi` en el PATH. Tu proyecto solo activa CUDA al compilar, con la opción que ya tenga (en llama.cpp, `-DGGML_CUDA=ON`). No hay variables que poner, ni compilador que elegir, ni lanzador con el que abrirlo después. Las librerías son las de NVIDIA para Linux, sin modificar.

*In English: [quick start](#quick-start-english).*

| Si quieres… | Ve a |
| --- | --- |
| Compilar un proyecto que ya usa CUDA | [Compilar](#compilar-un-proyecto-que-ya-usa-cuda) |
| Añadir CUDA a uno que no la usa | [Una muestra completa](#añadir-cuda-a-un-proyecto-que-no-la-usa) |
| Usar CUDA desde una app, sin `nvcc` | [Desde una app](#usar-cuda-desde-una-app-sin-nvcc) |
| Publicar tu motor para Mac Intel sin tener uno | [GitHub Actions](#compilarlo-en-github-sin-tener-un-mac) |
| Saber qué hubo que cambiar en llama.cpp, Ollama, Strata, PolyStrata y Basalt | [Motor por motor](#motor-por-motor-qué-hubo-que-ajustar-y-de-quién-es) |
| Saber cómo es el compilador por dentro | [CUDA-COMPILADOR.md](CUDA-COMPILADOR.md) |

## Instalar CUDA

**En un Mac con el driver xnu-nvg** la pone el instalador. Para ponerla al día, o si no quedó: `xnvg cuda`. Para quitarla: `xnvg cuda quitar`.

**En un Mac sin el driver**, para compilar (basta un Mac Intel con macOS 15 o posterior y las Command Line Tools de Apple; sin tarjeta):

```sh
git clone --depth 1 --branch claude/nvga-24H241 https://github.com/TheFormidable/xnu-nvg.git ~/xnu-nvg
~/xnu-nvg/tools/xnvg-cuda setup        # lo prepara, una vez: sin contraseña y sin usar la tarjeta
~/xnu-nvg/tools/xnvg-cuda instalar     # lo pone en el sistema; pide la contraseña si hace falta
```

- Descarga unos 3,8 GB y ocupa unos 7,2 GB. Con `export NVG_TOOLKIT_NO_EXTRAS=1` antes (solo el runtime, NVRTC y cuBLAS), 1,8 GB y 4,5 GB, en unos 10 minutos en un Mac de GitHub.
- Después, abre una ventana nueva de Terminal: las que ya estaban abiertas no conocen `nvcc`.
- En `/usr/local` solo pone enlaces, y no toca nada que ya hubiera. Si ese Mac tiene otro CUDA en `/usr/local/cuda`, se para y lo dice. `~/xnu-nvg/tools/xnvg-cuda desinstalar` lo quita todo.
- Lo que abre un programa queda copiado en `/Library/GPUBundles/xnu-nvg-cuda`, para cualquier usuario del Mac. `~/xnu-nvg` solo hace falta para compilar.

## Qué encuentra tu programa, y dónde

| Qué busca | Dónde está |
| --- | --- |
| El toolkit | `/usr/local/cuda`, con `bin`, `include`, `lib` y `lib64`. Es CUDA 12.9 |
| `nvcc` | `/usr/local/cuda/bin`, que está en el PATH de cada Terminal nueva. Entiende las opciones del de NVIDIA; por dentro es clang ([diferencias](CUDA-COMPILADOR.md#diferencias-entre-nvcc-y-clang)) |
| `nvidia-smi` | En el PATH: la tabla, `-L`, `--query-gpu=…`, `--query-compute-apps=…`, `-l` |
| CMake | `enable_language(CUDA)`, `find_package(CUDAToolkit)` y sus nombres (`CUDA::cudart`, `CUDA::cublas`, `CUDA::nvml`…), sin decirle nada. También el antiguo `find_package(CUDA)`, que usan OpenCV y otros proyectos con años |
| ccache y sccache | Guardan también lo compilado con CUDA. llama.cpp los usa él solo si los encuentra |
| El enlazador | `-lcuda`, `-lcudart`, `-lcublas`… en `/usr/local/cuda/lib` y en `/usr/local/lib`. Con la primera, también los nombres de Linux que acompañan a CUDA: `-lrt` (en un Mac no hace falta) y `-lstdc++` (es libc++) |
| Al ejecutarse, lo que se enlazó | Cada librería lleva escrito su sitio (`/usr/local/cuda/lib/libcudart.12.dylib`): sin `rpath` ni `DYLD_LIBRARY_PATH` |
| Al ejecutarse, con `dlopen` | `/usr/local/cuda/lib/libcuda.dylib`. Es la ruta que ya miran en un Mac, por ejemplo, Blender y Numba |
| Por su nombre de Linux | `libcuda.so.1` y `libnvidia-ml.so.1`, desde cualquier programa que use CUDA; y con su ruta, todas (`/usr/local/cuda/lib/libcublas.so.12`) |

Librerías: runtime (cudart), NVRTC, cuBLAS, cuFFT, cuRAND, cuSPARSE, cuSOLVER, NPP, nvJPEG, cuDNN 9, CUPTI 13, nvFatbin, NVML, NVENC, NVDEC y Optical Flow; OpenCL, solo por su nombre de Linux.

## Compilar un proyecto que ya usa CUDA

Como en Linux:

| Tu proyecto usa | Orden |
| --- | --- |
| CMake | `cmake -B build -DLA_OPCION_DE_CUDA=ON && cmake --build build -j 8` |
| Un `Makefile` que llama a `nvcc` | `make` |
| Un archivo suelto | `nvcc -O2 programa.cu -o programa` |
| Solo la API de CUDA, desde C o C++ | `cc programa.c -I/usr/local/cuda/include -L/usr/local/cuda/lib -lcuda -o programa` |

Si no compila, mira [lo que depende de tu código](#lo-que-depende-de-tu-código-en-un-mac) y [lo que todavía no se puede](#lo-que-todavía-no-se-puede).

## Añadir CUDA a un proyecto que no la usa

La muestra completa son tres archivos. Suma dos listas en la tarjeta y, si no hay tarjeta o se compiló sin CUDA, en el procesador.

**`CMakeLists.txt`**

```cmake
cmake_minimum_required(VERSION 3.20)
project(mi_motor CXX)
option(MI_MOTOR_CUDA "Usar una tarjeta NVIDIA" OFF)
if(MI_MOTOR_CUDA)
  enable_language(CUDA)                # el nvcc del PATH; antes de crear los programas
  find_package(CUDAToolkit REQUIRED)
endif()

add_executable(mi_motor main.cpp)
if(MI_MOTOR_CUDA)
  target_sources(mi_motor PRIVATE suma.cu)
  target_compile_definitions(mi_motor PRIVATE MI_MOTOR_CUDA)
  target_link_libraries(mi_motor PRIVATE CUDA::cudart)   # y CUDA::cublas, CUDA::nvrtc... si los usas
endif()
```

**`suma.cu`**

```cpp
#include <cuda_runtime.h>

__global__ void suma(float *a, const float *b, int n) {
  for (int i = blockIdx.x * blockDim.x + threadIdx.x; i < n; i += gridDim.x * blockDim.x) a[i] += b[i];
}

const char *suma_en_la_tarjeta(float *a, const float *b, int n) {   // nullptr, o por qué no se pudo
  float *da = nullptr, *db = nullptr;
  cudaError_t e = cudaMalloc(&da, n * sizeof *da);
  if (!e) e = cudaMalloc(&db, n * sizeof *db);
  if (!e) e = cudaMemcpy(da, a, n * sizeof *da, cudaMemcpyHostToDevice);
  if (!e) e = cudaMemcpy(db, b, n * sizeof *db, cudaMemcpyHostToDevice);
  if (!e) { suma<<<4, 256>>>(da, db, n); e = cudaGetLastError(); }
  if (!e) e = cudaMemcpy(a, da, n * sizeof *a, cudaMemcpyDeviceToHost);
  cudaFree(da); cudaFree(db);
  return e ? cudaGetErrorString(e) : nullptr;
}
```

**`main.cpp`**

```cpp
#include <cstdio>
#include <vector>
const char *suma_en_la_tarjeta(float *, const float *, int);

int main() {
  std::vector<float> a(1000, 1), b(1000, 2);
  const char *error = "compilado sin CUDA";
#ifdef MI_MOTOR_CUDA
  error = suma_en_la_tarjeta(a.data(), b.data(), 1000);
#endif
  if (error) for (int i = 0; i < 1000; i++) a[i] += b[i];   // sin tarjeta, con el procesador
  std::printf("%s: %g\n", error ? error : "en la tarjeta", a[999]);
}
```

```sh
cmake -B build -DMI_MOTOR_CUDA=ON && cmake --build build && ./build/mi_motor      # en la tarjeta: 3
```

Con un `Makefile`, estas tres líneas:

**`Makefile`**

```make
NVCC ?= nvcc
mi_motor: main.cpp suma.cu
	$(NVCC) -O2 -DMI_MOTOR_CUDA $^ -o $@
```

Lo que conviene copiar de ella:

- **La opción decide, no el sistema.** Nada de `if(APPLE)` para apagar CUDA: un Mac Intel puede tener una NVIDIA.
- `enable_language(CUDA)` va **antes** de crear los programas. Si no, CMake se para con «CUDA_ARCHITECTURES is empty».
- No escribas arquitecturas ni opciones de `nvcc` en el proyecto: quien compila las elige ([para qué tarjetas](#para-qué-tarjetas-compilar)).
- Si necesitas la versión de CUDA, `CUDAToolkit_VERSION`. `CMAKE_CUDA_COMPILER_VERSION` es la de clang.
- Pregunta a la tarjeta al arrancar y sigue con el procesador si contesta un error.

[`tools/probar-guia-cuda.sh`](../tools/probar-guia-cuda.sh) saca esos archivos de esta página, los compila y los ejecuta; pasa en cada cambio en un Mac limpio de GitHub.

## Usar CUDA desde una app, sin `nvcc`

Una app puede abrir CUDA solo si está, y arrancar igual donde no está:

**`hay_cuda.c`**

```c
#include <dlfcn.h>
#include <stdio.h>

int main(void) {
  void *cuda = dlopen("/usr/local/cuda/lib/libcuda.dylib", RTLD_NOW);
  int (*iniciar)(unsigned) = cuda ? dlsym(cuda, "cuInit") : NULL;
  int (*contar)(int *) = cuda ? dlsym(cuda, "cuDeviceGetCount") : NULL;
  int n = 0, error = iniciar ? iniciar(0) : -1;
  if (!error) error = contar(&n);
  printf("%d tarjetas, error %d\n", n, error);
}
```

- `cuInit` contesta 100 (`CUDA_ERROR_NO_DEVICE`) si no hay tarjeta o el driver no está cargado.
- Los núcleos se pueden compilar al vuelo con NVRTC (`/usr/local/cuda/lib/libnvrtc.dylib`), como en Linux.
- **Python:** `ctypes.CDLL("/usr/local/cuda/lib/libcuda.dylib")`, o el nombre que da `ctypes.util.find_library("cuda")`.
- macOS no busca librerías sueltas en `/usr/local/lib`. En un programa que no enlaza nada de CUDA, `dlopen("libcuda.so.1")` solo funciona si añades al enlazar `-Wl,-rpath,/usr/local/cuda/lib`. Con la ruta entera, siempre.

## Compilarlo en GitHub, sin tener un Mac

```yaml
jobs:
  mac-intel-cuda:
    runs-on: macos-15-intel
    steps:
      - uses: actions/checkout@v4
      - name: CUDA
        run: |
          git clone -q --depth 1 --branch claude/nvga-24H241 https://github.com/TheFormidable/xnu-nvg.git "$RUNNER_TEMP/xnu-nvg"
          "$RUNNER_TEMP/xnu-nvg/tools/xnvg-cuda" setup
          "$RUNNER_TEMP/xnu-nvg/tools/xnvg-cuda" instalar
      - name: Tu motor
        run: |
          cmake -B build -DMI_MOTOR_CUDA=ON -DCMAKE_CUDA_ARCHITECTURES="75;120"
          cmake --build build -j 4
```

Ahí no hay tarjeta: `native` no sirve (`nvcc` se para y lo dice) y la arquitectura se nombra. Si tu motor solo usa el runtime, NVRTC y cuBLAS, `NVG_TOOLKIT_NO_EXTRAS: 1` en `env` ahorra 2 GB de descarga.

## Para qué tarjetas compilar

| `-DCMAKE_CUDA_ARCHITECTURES=` | Para qué tarjetas sirve | La primera vez que arranca |
| --- | --- | --- |
| Sin decir nada (75) | Cualquiera desde la RTX 20 | Espera: el driver compila los núcleos para esa tarjeta y los guarda. En un motor grande, más de un minuto |
| `120` | Solo la serie RTX 50 | Al momento |
| `"75;120"` | Todas, y al momento en la serie RTX 50. Tarda el doble en compilar | Según la tarjeta |
| `native` | La de ese Mac | Al momento |

Con `nvcc` suelto es `-arch=sm_120`. Hay motores que ponen la suya si no dices nada: llama.cpp, `native`; Strata, PolyStrata y Basalt, la serie RTX 50. **Probado solo en una RTX 5050**; las demás tarjetas, no verificado.

## Lo que depende de tu código en un Mac

Esto no lo puede resolver el driver, porque está en el código de cada motor:

| Qué | Qué hacer |
| --- | --- |
| `linux/*.h`, `/proc`, `/sys`, `/dev/nvidia*`, *huge pages* | Una rama para macOS. Lo que las librerías de NVIDIA piden a Linux por dentro ya lo atiende el driver |
| «Mac = Metal»: `if(APPLE)`, `platform == "darwin"` | Que mande la opción de CUDA, o preguntar a `nvidia-smi` |
| Metal y CUDA a la vez | Los dos pueden estar en un programa, pero son la misma tarjeta: no cuentes dos. En llama.cpp, `-DGGML_METAL=OFF` al compilar |
| La biblioteca de C++ de macOS (libc++) no es la de GCC | `std::jthread` pide Xcode 26; no hay `std::atomic<std::shared_ptr>`; los números al azar salen en otro orden |
| Opciones del enlazador de GNU (`--wrap`) | No existen en macOS |
| `asm` con `%globaltimer` | `%%globaltimer`, que vale en los dos compiladores |
| Un motor que solo se reparte compilado para Linux (los paquetes de PyTorch, un contenedor) | No funciona: hay que compilarlo para Mac |

## Lo que todavía no se puede

| Qué | Qué pasa | Estado |
| --- | --- | --- |
| Enlazar código de tarjeta entre archivos (`-rdc=true`, `-dlink`) | `nvcc` se para y lo dice | Pendiente, nuestro |
| `__cluster_dims__` en un núcleo | No compila, y el mensaje dice cómo dar la forma del grupo al lanzar ([ejemplo](CUDA-COMPILADOR.md#en-el-código)) | Pendiente, nuestro |
| Un proyecto que exige CUDA 13 (`find_package(CUDAToolkit 13)`) | El toolkit es el 12.9, aunque el driver ya habla 13.5 | Pendiente, nuestro |
| Usar la tarjeta como `root` o desde un servicio del sistema | El driver solo la da a programas de un usuario | Es así a propósito |
| Una app aislada (*sandbox*: las de la App Store) | Encuentra las librerías, pero `cuInit` da 999: macOS no la deja abrir una de las dos conexiones de CUDA con el driver | Pendiente, nuestro: [la causa](../k1-results/cuda-20261231-estandar/RESUMEN.md#2-otros-tipos-de-app), sabida; el arreglo, en un paquete próximo |
| Varias tarjetas (NCCL) y métricas de hardware (nvperf) | No están | Sin planes |

## Probar y ver qué pasa

- `nvidia-smi`: si sale la tarjeta, el driver está cargado. Enseña también su memoria: es una para todos los programas, y con otro modelo cargado el tuyo acaba en `out of memory`.
- `NVG_STDERR=1 ./tu-programa`: lo que hace el driver por dentro. Sin eso no escribe nada en tu salida. Lo que rechaza queda además en el registro del sistema: `log show --last 5m --predicate 'subsystem == "com.theformidable.xnu-nvg.metal"'`.
- `~/xnu-nvg/tools/xnvg-cuda gpu ORDEN`: para pruebas, con límite de tiempo, de una en una y mirando si la tarjeta dio un error (Xid). Si da uno, no repitas la prueba sin saber por qué.
- Un motor se comprueba mejor contra el procesador. En llama.cpp, `build/bin/test-backend-ops test -b CUDA0`.

## Repartir lo compilado

No hay nada que preparar: el programa pide sus librerías en `/usr/local/cuda/lib`, y ahí están en cualquier Mac con xnu-nvg. **No incluyas librerías de NVIDIA**: cada usuario las descarga de NVIDIA al instalar CUDA.

Firmada con *hardened runtime*, como pide Apple para repartir fuera de la App Store, la encuentra igual y sin permisos (*entitlements*) especiales: probado el 31-dic-2026, con el SIP que pide este driver. Aislada (*sandbox*), [todavía no](#lo-que-todavía-no-se-puede).

Para que el mismo programa abra también en un Mac sin CUDA, no la enlaces con él: ábrela con [`dlopen`](#usar-cuda-desde-una-app-sin-nvcc), o pon CUDA en un módulo aparte y cárgalo si está (en llama.cpp, `-DGGML_BACKEND_DL=ON`).

## Motor por motor: qué hubo que ajustar, y de quién es

Cinco motores corren ya con este CUDA en un Mac Intel. Aquí está todo lo que hizo falta en cada uno además de activar CUDA. **Nuestro** es lo que le faltaba al driver o a su toolkit: se arregla aquí, y ningún motor tiene que hacer nada. **Del motor** es lo que está en su código, y haría falta en un Mac con cualquier CUDA.

| Motor | Su opción de CUDA | El código de su autor, sin tocar |
| --- | --- | --- |
| [llama.cpp](#llamacpp) | `-DGGML_CUDA=ON` (y Metal apagado, `-DGGML_METAL=OFF`) | Compila y genera en la tarjeta |
| [Ollama](#ollama) | `-DGGML_CUDA=ON`, sobre su propio ajuste para Mac (`--preset darwin`) | Compila y genera en la tarjeta |
| [Strata](#strata) y [PolyStrata](#polystrata) | `-DSTRATA_ENABLE_CUDA=ON` | Le faltan 11 líneas en un archivo, que son del motor. Con ellas compila con su orden normal |
| [Basalt](#basalt-experimental) | Ninguna: es solo para CUDA | No compila: no tiene versión para macOS y pide CUDA 13 |

### Lo que era nuestro

| Lo que hubo que hacer en el motor | En cuáles | Causa | Estado |
| --- | --- | --- | --- |
| Compilar con una herramienta nuestra, o con un guion lleno de opciones de clang | Los cinco | `nvcc` y el toolkit no estaban donde una compilación los busca | Resuelto (31-dic-2026) |
| Escribir en cada programa la carpeta de las librerías (`rpath`), y no poder moverla | Los cinco | Las librerías no tenían un sitio fijo en el Mac | Resuelto: cada una lleva escrito el suyo |
| Un sustituto de `nvidia-smi` | Strata | No había | Resuelto |
| Quedarse sin NVML (memoria libre, temperatura) | llama.cpp, Strata, PolyStrata, Basalt | La piden por su nombre de Linux (`libnvidia-ml.so.1`) y macOS no la buscaba en su sitio | Resuelto |
| Traducir opciones de `nvcc` (`--extended-lambda`, `-use_fast_math`) | Strata, PolyStrata | Nuestro compilador no las entendía | Resuelto |
| Una cabecera de más: `alignas` en memoria `__shared__`, y `__ldcs`, `__ldcg` y `__stcs` | Strata, PolyStrata | clang rechaza lo primero, y NVIDIA solo da lo segundo a su `nvcc` | Resuelto: lo pone nuestro `nvcc` |
| Apagar un núcleo (`STRATA_CUDA_NO_TMA`) | Strata, PolyStrata | El clang de entonces no escribía PTX 8.6 | Resuelto: clang 23 |
| Cambiar una línea para que no descarte una RTX 50 | Ollama | Lo compilábamos para una serie anterior a la tarjeta | Resuelto: compilado para la tarjeta no hace falta |
| Escribir a mano `__nv_atomic_load_n` y `__nv_atomic_fetch_add` | Basalt | clang no las tenía | Resuelto |
| Usar el runtime compartido en vez del estático | Basalt | El estático no existe para macOS | Resuelto: su nombre lleva al compartido |
| No poder hacer una librería propia con núcleos, ni compilar con `native` | llama.cpp | Nuestro `nvcc` no entendía dos cosas que CMake hace en un Mac | Resuelto (31-dic-2026) |
| Nada que se pudiera hacer: no compilaba | Los que usan el `find_package(CUDA)` antiguo de CMake | Nuestro `nvcc` estaba suelto en `/usr/local/bin`, no quitaba las comillas de las opciones y no hacía la lista de archivos como el de NVIDIA | Resuelto (1-ene-2027) |
| Volver a compilar todo cada vez, aunque hubiera ccache | llama.cpp y cualquiera con ccache | Nuestro `nvcc` no escribía en un archivo el texto que ccache le pide | Resuelto (1-ene-2027) |
| Apagar Metal porque, con Metal y CUDA en el mismo programa, se cerraba al abrir | llama.cpp | El compilador de NVIDIA se caía con 20 de los núcleos que llama.cpp trae para Metal, tal como se los daba nuestro driver de Metal | Resuelto en el próximo paquete del driver: en la tarjeta, con los dos dentro, abre y va a 54,2 t/s (31-dic-2026) |
| Nada que se pudiera hacer: un archivo no compilaba (`nanf`) | CTranslate2 | clang no trae 33 de las formas de función que `nvcc` da a la tarjeta | Resuelto (1-ene-2027): están todas menos [una](CUDA-COMPILADOR.md#en-el-código), y una prueba las revisa |
| Nada que se pudiera hacer: no compilaba | candle, y lo que use `cudarc` desde Rust | `nvcc --version` no daba la versión en la línea en que la da el de NVIDIA, y se juzgaba el código del procesador al compilar para la tarjeta | Resuelto (1-ene-2027) |
| Nada que se pudiera hacer: un archivo no compilaba | stable-diffusion.cpp | Una tabla suya de funciones del procesador acababa en el código de tarjeta | Resuelto (1-ene-2027) |
| Dar la forma del grupo al lanzar, en vez de con `__cluster_dims__` | Basalt | clang no la lleva al código de tarjeta | **Pendiente** |
| Las llamadas de CUDA 13 con su forma de CUDA 12 (`cudaMemcpyBatchAsync`, `cudaGraphAddNode`) | Basalt | El toolkit es el 12.9 | **Pendiente** |
| `%%globaltimer` en vez de `%globaltimer`, y variables normales en vez de `constexpr` en un `asm` | Basalt | clang es más estricto que `nvcc` | **Pendiente**. Escrito así vale en los dos |

### Lo que es del motor

| Motor | Qué | Dónde está hecho |
| --- | --- | --- |
| Strata y PolyStrata | `engine/src/core/pinned.cu` incluye `linux/mman.h` y pide las páginas de memoria grandes de Linux. En macOS, 11 líneas: páginas normales | En la rama de Mac de cada fork |
| Strata y PolyStrata | Usan `std::jthread`, que en un Mac pide Xcode 26 | Nada que cambiar: hay que tenerlo |
| Strata y PolyStrata | Su instalador y su panel dan por hecho que en un Mac se usa Metal (`terminal/setup.py`, `terminal/strata_control/targets.py`, `terminal/tools/strata_mcp.py`; en Strata, también dos archivos de `app/host/server`) | En la rama de Mac de cada fork |
| Strata | Su app de escritorio para Intel, y que los hilos que esperan no ocupen el procesador (`STRATA_POOL_SPIN_US=50`) | En su rama de Mac |
| llama.cpp | En un Mac activa Metal aunque le pidas CUDA, y toma la misma tarjeta por dos | Con su propia opción: `-DGGML_METAL=OFF` al compilar |
| Ollama | La orden corta de su documentación (`-DOLLAMA_LLAMA_BACKENDS=cuda_v13`) se para en cualquier Mac: «`install TARGETS RUNTIME_DEPENDENCIES given no FRAMEWORK DESTINATION`» | Sin tocarlo: se compila con su ajuste para Mac. El arreglo es una línea suya en `llama/server/CMakeLists.txt`: añadir `FRAMEWORK DESTINATION "${_base_dest}/${OLLAMA_RUNNER_DIR}" COMPONENT llama-server` al `install(TARGETS ggml-cuda …)` |
| Basalt | Su parte del sistema es de Linux y Windows: procesador, memoria, archivos, procesos. Y su C++ cuenta con la biblioteca de GCC | En su rama de Mac: una capa de unas 300 líneas y arreglos pequeños ([BASALT.md](BASALT.md)) |

### llama.cpp

```sh
git clone https://github.com/ggml-org/llama.cpp && cd llama.cpp
cmake -B build -DGGML_CUDA=ON -DGGML_METAL=OFF
cmake --build build --config Release -j 8
build/bin/llama-bench --list-devices                             # tu tarjeta es CUDA0
build/bin/llama-cli -m MODELO.gguf --device CUDA0 -ngl 99
```

**Probado así el 31-dic-2026** en una RTX 5050 con el código de su autor sin tocar (`b4db4ebf`): 11 minutos de compilación, código para esa tarjeta y Qwen3.5-9B Q4_K_M con sus 33 capas en ella a 54,3 t/s.

- **Por qué se apaga Metal:** llama.cpp lo activa en cualquier Mac. Con los dos, tu tarjeta sale dos veces (`CUDA0` y `MTL0`) y reparte el modelo entre las dos, que son la misma. Además, con el paquete `cand14` del driver y los anteriores, un llama.cpp con Metal se cierra al abrir ([causa](#lo-que-era-nuestro)).
- **Para repartirlo:** `-DCMAKE_CUDA_ARCHITECTURES="75;120"`, `-DGGML_NATIVE=OFF` y, si ese Mac tiene el OpenSSL de Homebrew, `-DLLAMA_OPENSSL=OFF`: si no, lo enlaza y no arranca donde no esté.
- **Comprobarlo contra el procesador:** `build/bin/test-backend-ops test -b CUDA0`, unos 9 minutos. En la RTX 5050 pasan las 24 832.

#### Que quepan todas las capas

Con una parte del modelo en el procesador, la velocidad cae: Qwen3.5-9B Q4_K_M da unos 54 t/s con sus 33 capas en la tarjeta, de 38 a 40 con 31 y 35,5 con 30.

- **Con 5450 MiB de memoria de vídeo libres o más:** `-ngl 99 -fit off -ub 256 -c 2048`. El programa llena unos 5350 MiB; con `-ub 512`, que es lo que llama.cpp pone si no se dice, unos 250 más.
- **Con menos:** `GGML_CUDA_ENABLE_UNIFIED_MEMORY=1` delante de la misma orden. Es la memoria unificada de CUDA y va a la misma velocidad.
- **Sin esas opciones, llama.cpp deja 1024 MiB sin usar** y, para conseguirlo, puede dejar en el procesador parte de una capa aunque escriba que ha puesto «33/33»: así bajó a 38 t/s. La línea que lo dice es `CUDA0 model buffer size`: 4861 MiB con este modelo entero en la tarjeta.

### Ollama

```sh
git clone https://github.com/ollama/ollama && cd ollama           # necesita Go
cmake -S llama/server --preset darwin -DGGML_CUDA=ON -DGGML_METAL=OFF -DCMAKE_CUDA_ARCHITECTURES=native
cmake --build build/llama-server-darwin --target llama-server --parallel 8
go build -trimpath .
./ollama serve
```

**Probado así el 31-dic-2026** en una RTX 5050 con `v0.40.25` sin tocar: 11 minutos de compilación y el mismo modelo a 39,6 t/s, con 31 de sus 33 capas en la tarjeta.

- **Por qué 31 capas:** el servidor que usa Ollama deja 1024 MiB de la tarjeta sin usar. Con más memoria libre entran las 33, y va a la velocidad de llama.cpp (52,7 t/s ese mismo día).
- **Si antes probaste la orden corta de su documentación, borra la carpeta `build`:** deja en ella un servidor sin CUDA, y `./ollama` lo encuentra primero.
- **La arquitectura importa.** Ollama compara la de la tarjeta con las que lleva compiladas y, si no está, sigue solo con el procesador («skipping CUDA device — compute capability not in compiled architectures»). `native` pone la de ese Mac; para repartirlo, nómbralas todas.
- Nuestro fork, [`mac-intel-cuda`](https://github.com/TheFormidable/ollama/tree/mac-intel-cuda), lleva una línea que admite una tarjeta más nueva que el código. Era para eso, y compilado así no hace falta.

### Strata

```sh
git clone -b mac-intel-cuda-64056e7d https://github.com/TheFormidable/Strata && cd Strata      # Xcode 26
cmake -S engine -B build -DCMAKE_BUILD_TYPE=Release -DSTRATA_ENABLE_CUDA=ON -DCMAKE_CUDA_ARCHITECTURES=native
cmake --build build --target strata -j 8
```

- Esa rama es la versión 0.2.42 de [su autor](https://github.com/Niko1221/Strata) más lo que es del motor: las 11 líneas, reconocer un Mac Intel con NVIDIA y la app. De lo suyo, `tools/macos_cuda_build.sh`, `macos_cuda_clang.sh`, `macos_cuda_compat.h` y `nvidia_smi_mac.py` eran para lo que nos faltaba a nosotros: con CUDA instalada ya no hacen falta.
- La app de escritorio y cómo se instala: [`app/desktop/MAC_INTEL.md`](https://github.com/TheFormidable/Strata/blob/mac-intel-cuda-64056e7d/app/desktop/MAC_INTEL.md) de esa rama.
- El motor solo acepta identificadores de tokens. Los modelos preparados para él (*packs*) los hace la app.

### PolyStrata

```sh
git clone -b experimental/macos-intel-cuda-739e18e https://github.com/TheFormidable/PolyStrata && cd PolyStrata      # Xcode 26
cmake -S engine -B build -DCMAKE_BUILD_TYPE=Release -DSTRATA_ENABLE_CUDA=ON -DCMAKE_CUDA_ARCHITECTURES=native
cmake --build build --target strata-poly -j 8
```

- La rama es la versión del 24-dic de [su autor](https://github.com/simplexai-labs/PolyStrata) con las mismas 11 líneas y lo que cuenta su [`docs/MAC_INTEL_CUDA.md`](https://github.com/TheFormidable/PolyStrata/blob/experimental/macos-intel-cuda-739e18e/docs/MAC_INTEL_CUDA.md). Sus guiones `tools/macos_cuda_*` tampoco hacen falta ya para compilar.
- Con Qwen3.5-9B Q4_K_M da los mismos tokens que llama.cpp (22-dic: 16 contra el procesador y 48 contra la tarjeta). De sus 248 pruebas que piden tarjeta se corrieron 60 ese día: 50 pasan, 8 se omiten y 2 fallan (`gemm_w16_parity` y `prefill_fused_iq_test_q2n`), sin causa conocida.

### Basalt (experimental)

[Basalt](https://github.com/jesdga95/basalt) es un motor hecho solo para la serie RTX 50. Su autor lo publica para Linux y Windows, con CUDA 13. El puerto está en la rama [`macos-intel-354283a`](https://github.com/TheFormidable/basalt/tree/macos-intel-354283a) de nuestro fork (52 archivos) y no se le ha propuesto. **El caso entero**, paso a paso, con lo que falló y cómo se midió, y la comparación con Strata y PolyStrata: [BASALT.md](BASALT.md).

Es el que enseña qué nos falta: los tres **pendientes** de la tabla de arriba salieron de él. Mientras tanto, esa rama se compila así:

```sh
git clone -b macos-intel-354283a https://github.com/TheFormidable/basalt && cd basalt      # Xcode 26
cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_CUDA_ARCHITECTURES=120 -DBASALT_MODELS="qwen4exp;gemma4" \
  -DBASALT_PYTHON_ENV=OFF -DCMAKE_CUDA_FLAGS=-DNVG_CUDA_CLUSTER_DIMS_AT_LAUNCH
cmake --build build --target basalt basalt-bench -j 4      # los deja en bin/
```

La última opción promete que la forma de cada grupo se da al lanzar, y en esa rama solo es verdad para esos dos modelos.

## Qué está validado en la tarjeta

Todo en una RTX 5050 de 8 GB con el driver 620.85.02. Otras tarjetas: **no verificado**.

| Qué | Estado |
| --- | --- |
| Runtime, NVRTC, cuBLAS, NVML y memoria unificada | Sí ([CUDA-UVM.md](CUDA-UVM.md)) |
| cuRAND, cuFFT, cuSPARSE, cuSOLVER, NPP, nvJPEG y cuDNN 9 | Sí, una prueba de cada una comprobada contra el procesador (`tools/cuda-libs-prueba.sh`) |
| CUPTI 13 | Admite la tarjeta y entrega los registros de las copias de memoria. Un programa incluye `<nvg_cupti_cuda12.h>` en vez de `<cupti.h>`. Los demás registros: no verificado ([detalle](CUDA-UVM.md#cupti-y-la-rtx-5050)) |
| CUDA instalada, el entorno de una Terminal recién abierta y el código original de cada motor | Sí (31-dic): llama.cpp y Ollama, compilados en ese Mac y generando texto; y la muestra de esta página. Strata y PolyStrata, compilados así: generar en la tarjeta, no verificado ([datos](../k1-results/cuda-20261231-estandar/RESUMEN.md)) |
| llama.cpp sin modificar, `test-backend-ops` entera | 24 832 de 24 832, en siete arranques de Sequoia (22 a 25-dic) y en macOS 26.7.5 (31-dic) |
| Los cinco motores, generando desde su paquete | Sí, en pruebas cortas (25-dic): [velocidades](#los-cinco-motores-de-un-vistazo-25-dic-2026) |
| Las apps de escritorio | La de Strata anterior (0.2.39) cargó Qwen4-35B y chateó (23-dic); la nueva abre. La de Ollama, abierta y con su servidor, y chatear con clics: no verificado |
| Métricas de hardware (nvperf) y varias tarjetas (NCCL) | No están conectadas |

### macOS 26

**llama.cpp y Ollama van como en Sequoia** (macOS 26.7.5, siempre con Qwen3.5-9B Q4_K_M y sus 33 capas en la tarjeta).

| Qué | macOS 26.7.5 | Sequoia |
| --- | --- | --- |
| llama.cpp `b4db4ebf` sin modificar | 53,2 t/s (28-dic, media de cuatro corridas) y 54,2 (31-dic, una) | 53,7 t/s |
| Lo mismo con la memoria unificada | 53,5 t/s (28-dic) y 53,8 (29-dic) | 53,0 t/s |
| `test-backend-ops`, entera | 24 832 de 24 832 (31-dic, 9 min) | 24 832 de 24 832, en siete arranques |
| Ollama `v0.40.25`, con la línea de su fork | 52,7 t/s (31-dic, una corrida) | 54,7 t/s (25-dic, una corrida) |

llama.cpp escribe el mismo texto que en Sequoia, y no hubo ningún Xid ([28-dic](../k1-results/cuda-20261228-macos26/RESUMEN.md), [31-dic](../k1-results/cuda-20261231-cand13/RESUMEN.md)). La tanda de CUDA pasa también, entera ([CUDA-UVM.md](CUDA-UVM.md#la-tanda-de-cuda)). Strata, PolyStrata y Basalt generaron el 30-dic, sin comparar su velocidad con la de Sequoia.

## Los cinco motores, de un vistazo (25-dic-2026)

La velocidad de cada paquete publicado, en la RTX 5050 y en macOS 15. **No compara los motores entre sí**: cada cifra es de un modelo y una pregunta distintos. La comparación con el mismo modelo está en [BASALT.md](BASALT.md#basalt-strata-y-polystrata-con-el-mismo-modelo).

| Motor | Versión | Modelo | Velocidad |
| --- | --- | --- | --- |
| [llama.cpp](https://github.com/ggml-org/llama.cpp) | `b13705`, sin modificar | Qwen3.5-9B Q4_K_M | 54,6 t/s |
| [Ollama](https://github.com/ollama/ollama) | `v0.40.25`, con una línea | El mismo | 54,7 t/s |
| [PolyStrata](https://github.com/simplexai-labs/PolyStrata) | `739e18e9`, en su rama de Mac | El mismo | 49,3 t/s |
| [Strata](https://github.com/Niko1221/Strata) | 0.2.42 (`64056e7d`), en su rama de Mac | Qwen4-35B-A3B IQ2_XXS, que no cabe en la tarjeta | De 43 a 45 t/s |
| [Basalt](https://github.com/jesdga95/basalt) | `354283a`, en su rama de Mac | Qwen4-35B-A3B NVFP4, que no cabe en la tarjeta | 74,1 t/s (52,4 en la primera petición) |

- Son pruebas cortas: una corrida de llama.cpp, de Ollama y de Basalt, y dos de Strata; de PolyStrata no consta cuántas. Ningún Xid.
- **Lo que haga el Mac a la vez cuenta mucho.** Strata dio de 43 a 45 t/s con el Mac con poca carga y de 28 a 39 con el Mac cargado.
- La primera vez iban mucho más lentos (llama.cpp, 15,9 t/s), porque aquellos paquetes llevan código de una serie anterior y el driver lo compila para la tarjeta. Compilado para la tarjeta no pasa.

## Paquetes ya compilados

Cada motor tiene un paquete para Mac Intel en su fork, *Release* `mac-intel-0.1` (25-dic, versión previa): [llama.cpp](https://github.com/TheFormidable/llama.cpp/releases/tag/mac-intel-0.1), [Ollama](https://github.com/TheFormidable/ollama/releases/tag/mac-intel-0.1), [Strata](https://github.com/TheFormidable/Strata/releases/tag/mac-intel-0.1), [PolyStrata](https://github.com/TheFormidable/PolyStrata/releases/tag/mac-intel-0.1) y [Basalt](https://github.com/TheFormidable/basalt/releases/tag/mac-intel-0.1).

- **Qué piden:** macOS 15 o posterior, un procesador con AVX2, xnu-nvg y una tarjeta RTX 50. Ninguno lleva librerías de NVIDIA ni modelos.
- **Instalar** llama.cpp, Strata, PolyStrata o Basalt: descomprimir y ejecutar una vez `./instalar.command`. Baja su propia copia del toolkit; todavía no aprovecha la de `/usr/local/cuda`.
- **Ollama:** los dos ficheros de su *Release* en la misma carpeta, y `./instalar-ollama-app.command`.
- **La app de Strata:** [`tools/install_app.sh`](https://github.com/TheFormidable/Strata/blob/mac-intel-cuda-64056e7d/tools/install_app.sh) de su rama, que baja también el motor.
- **Basalt:** su servidor es Python y va en el código de la rama ([`docs/macos.md`](https://github.com/TheFormidable/basalt/blob/macos-intel-354283a/docs/macos.md)).
- **Cómo se hacen:** [`motores-actualizar.yml`](../.github/workflows/motores-actualizar.yml) los compila en un Mac de GitHub y [`tools/motores/empaquetar.sh`](../tools/motores/empaquetar.sh) los empaqueta.
- **No verificado:** instalar cualquiera de ellos desde cero en un Mac que no tenga nada, la app de Ollama abierta y la de Strata generando texto.

## Quick start (English)

**CUDA on an Intel Mac, where Linux has it.** On a Mac with an NVIDIA card and the xnu-nvg driver, the toolkit is at `/usr/local/cuda`, with `nvcc` and `nvidia-smi` in the PATH of every new Terminal window and every library in `/usr/local/lib`. Your project needs nothing but its own CUDA switch: no variables, no toolchain file, no launcher. The libraries are NVIDIA's own for Linux, unmodified (CUDA 12.9, driver 620.85.02); `nvcc` is clang 23 taking NVIDIA's options.

```sh
cmake -B build -DGGML_CUDA=ON -DGGML_METAL=OFF && cmake --build build -j 8      # llama.cpp, for example: its unmodified source
```

**To build without the driver or a card** (an Intel Mac with macOS 15 or later and Apple's Command Line Tools; GitHub's `macos-15-intel` runner works, [example above](#compilarlo-en-github-sin-tener-un-mac)):

```sh
git clone --depth 1 --branch claude/nvga-24H241 https://github.com/TheFormidable/xnu-nvg.git ~/xnu-nvg
~/xnu-nvg/tools/xnvg-cuda setup        # once: 3.8 GB to download, 7.2 GB on disk (1.8 and 4.5 with NVG_TOOLKIT_NO_EXTRAS=1)
~/xnu-nvg/tools/xnvg-cuda instalar     # links in /usr/local; `desinstalar` removes them. Nothing already there is touched
```

**To add CUDA to a project that has none:** `enable_language(CUDA)` before the targets, `find_package(CUDAToolkit REQUIRED)`, and link `CUDA::cudart`. [Three complete files](#añadir-cuda-a-un-proyecto-que-no-la-usa) that also run without a card.

**From an app, without `nvcc`:** `dlopen("/usr/local/cuda/lib/libcuda.dylib")`, then `cuInit(0)`, which returns 100 when there is no card. Compile kernels at run time with NVRTC. A bare `dlopen("libcuda.so.1")` works in any program that links a CUDA library; in one that links none, macOS wants the full path or `-Wl,-rpath,/usr/local/cuda/lib`.

**Which cards:** with no architecture named, one PTX that runs on every card since the RTX 20 series, which the driver compiles the first time. `-DCMAKE_CUDA_ARCHITECTURES=native` builds for the card in the Mac, and `"75;120"` ships both. Only an RTX 5050 has been tested.

**What your code has to do itself on a Mac:** no Linux headers (`linux/*.h`, `/proc`, huge pages); do not take Mac to mean Metal; `std::jthread` needs Xcode 26; GNU linker options such as `--wrap` do not exist.

**Not there yet:** relocatable device code (`-rdc=true`), `__cluster_dims__` on a kernel (pass the cluster shape at launch), projects that require CUDA 13, root processes and system daemons, and sandboxed apps (macOS refuses them one of CUDA's two connections to the driver). Hardened-runtime apps work, with no special entitlement.

**Status:** the unmodified sources of llama.cpp and Ollama build with their own CUDA switch and run on an RTX 5050 (Dec 31, 2026): Qwen3.5-9B Q4_K_M at 54.3 t/s with all 33 layers on the card, and at 39.6 t/s in Ollama, which keeps 1 GB of it free and left 2 layers on the CPU. On a Mac both turn Metal off (`-DGGML_METAL=OFF`): with the two, the same card counts as two. [What each engine needed, and whose it was](#motor-por-motor-qué-hubo-que-ajustar-y-de-quién-es).
