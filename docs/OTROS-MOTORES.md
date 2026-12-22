# Usar otro motor de inferencia con nuestro CUDA (macOS Intel)

Para autores y usuarios de motores de inferencia: cómo compilar un motor con backend CUDA y ejecutarlo en una GPU NVIDIA en macOS Intel con xnu-nvg. Las librerías son las de NVIDIA para Linux, sin modificar; nuestro código solo adapta la ABI.

El ejemplo real es llama.cpp con Qwen3.5-9B. Todo lo que hace está en [`tools/cuda-llama.sh`](../tools/cuda-llama.sh).

## Qué está validado

| Qué | En GPU (RTX 5050) |
| --- | --- |
| libcuda, libcudart, NVRTC, cuBLAS, NVML, memoria unificada | Sí ([CUDA-UVM.md](CUDA-UVM.md)) |
| llama.cpp + Qwen3.5-9B Q4_K_M, `test-backend-ops` | Sí (driver 620.85.02: 32/33 capas ~42 t/s; con memoria unificada 33/33 ~54 t/s; 14 980 OK) |
| cuRAND, cuFFT, cuSPARSE, cuSOLVER, NPP, nvJPEG, cuDNN 9 | Sí, una prueba básica de cada una verificada por CPU (`tools/cuda-libs-prueba.sh`, driver 620.85.02; cuDNN sobre reinicio17) |
| CUPTI (trazado de actividad y callbacks) | **No.** Conectada, pero en GPU no entrega registros (`CUPTI_ERROR_INVALID_DEVICE`) |
| nvperf (métricas de hardware del Profiler API), NCCL (varias GPUs) | No conectadas |
| PolyStrata | No (ver al final) |

## Requisitos

- macOS 15 en Intel/AMD x86-64 con xnu-nvg instalado, y el NVGRM compilado con `--uvm` (`ioreg -r -c XnuNvgRM -d 1 | grep xnvg-uvm` debe decir `ready`).
- Las librerías del driver y del toolkit CUDA 12.9 en `~/xnu-nvg/vendor-local/620.85.02`.

## Pasos (llama.cpp)

Desde el repositorio, en Terminal:

```sh
tools/cuda-llama.sh deps && tools/cuda-llama.sh build && tools/cuda-llama.sh run ~/Downloads/MODELO.gguf
```

- `deps` descarga, con SHA-256 o commit fijo: LLVM 19.1.7, CMake 3.31.8, llama.cpp y las cabeceras y librerías CUDA 12.9.
- `build` crea las `.dylib` (`native/cuda/build_cuda_dylib.sh`), monta el árbol de toolkit en `vendor-local/cuda-sdk` y compila.
- `run`, `ops` (compara cada operación GPU con CPU) y `chat` usan la GPU. La primera ejecución tarda unos 3,5 min (el JIT de NVIDIA compila el PTX; luego va a la caché).

Para otra librería del toolkit: `tools/cuda-toolkit.sh ~/xnu-nvg/vendor-local/620.85.02 sdk && native/cuda/build_cuda_dylib.sh`.

## Adaptar tu motor

No hay `nvcc` para macOS. Se compila con **clang `-x cuda`** (LLVM oficial; el clang de Apple no tiene NVPTX).

Opciones comunes para los `.cu`:

```sh
S=~/xnu-nvg/vendor-local/cuda-sdk; LLVM=~/xnu-nvg/vendor-local/cuda-build/LLVM-19.1.7-macOS-X64; sdk=$(xcrun --sdk macosx --show-sdk-path)
CUDA_FLAGS="--cuda-path=$S --cuda-gpu-arch=sm_90 -Wno-unknown-cuda-version -D_ALLOW_UNSUPPORTED_LIBCPP -D__CUDA_ARCH_LIST__=900 \
 -Xclang -target-sdk-version=12.5 -include $S/nvg-compat/nvg_cuda_clang_fix.h -isysroot $sdk -nostdinc++ \
 -isystem $S/nvg-compat -isystem $LLVM/lib/clang/19/include/cuda_wrappers -isystem $sdk/usr/include/c++/v1"
```

Con CMake, además:

```sh
-DCMAKE_CUDA_COMPILER=$LLVM/bin/clang++ -DCUDAToolkit_ROOT=$S -DCMAKE_CUDA_FLAGS="$CUDA_FLAGS" -DCMAKE_CUDA_ARCHITECTURES=90 \
-DCMAKE_CUDA_RUNTIME_LIBRARY=Shared -DCMAKE_SHARED_LIBRARY_SONAME_CUDA_FLAG=-Wl,-install_name,@rpath/ \
-DCMAKE_SHARED_LINKER_FLAGS=-Wl,-no_fixup_chains -DCMAKE_BUILD_RPATH=<repo>/build
```

## Fallos concretos y su arreglo

| Síntoma o causa | Arreglo |
| --- | --- |
| No existe `nvcc` en macOS | `-DCMAKE_CUDA_COMPILER=clang++` de LLVM; `bin/ptxas` y `bin/fatbinary` del árbol llaman a las librerías de NVIDIA |
| El proyecto pasa flags de `nvcc` (`-use_fast_math`, lambdas extendidas) | Cambiarlos por `-Xarch_device -ffast-math -Xarch_device -fno-finite-math-only`; sin lo segundo se rompen las máscaras con `-inf` |
| clang rechaza libc++ | `-D_ALLOW_UNSUPPORTED_LIBCPP` |
| Con `-isysroot`, clang toma la versión del SDK de macOS como versión de CUDA y usa la API de lanzamiento antigua | `-Xclang -target-sdk-version=12.5` |
| `__signbitd` declarado dos veces (SDK de macOS y clang) | `-isystem $S/nvg-compat` (nuestro `math.h`) |
| `-nostdinc++` quita los envoltorios CUDA | `-isystem .../clang/19/include/cuda_wrappers` |
| El `ld` de Apple se cae al enlazar la librería CUDA | `-Wl,-no_fixup_chains` |
| La librería no se encuentra al ejecutar | `install_name` `@rpath/` y rpath a `<repo>/build` (no mover esa carpeta) |
| El código de host elige rutas según la arquitectura y no la ve | `-D__CUDA_ARCH_LIST__=900` (lo define `nvcc`) |
| Xid 13 «Illegal Instruction Parameter» en `__reduce_*_sync` | clang < 21 invierte valor y máscara: `-include nvg_cuda_clang_fix.h` |
| Qwen se cae (`out_of_range`) en el 2.º mensaje del chat | No usar `--jinja` |
| No caben todas las capas en VRAM | `GGML_CUDA_ENABLE_UNIFIED_MEMORY=1 ... -ngl 99` (memoria unificada), o `-ngl auto -fitt 256 -ub 256` |

## Cosas que un motor hecho para Linux da por hecho

- `/proc`, `/sys` y `/dev/nvidia*` en el programa: en macOS no existen (dentro de las librerías de NVIDIA los atendemos nosotros).
- `nvcc`, `-lrt`, `-ldl`, nombres `.so`, `LD_LIBRARY_PATH`: en macOS son `.dylib` y rpath.
- `fork` sin `exec`, memoria compartida SysV o red dentro de las librerías de NVIDIA: se rechazan.
- Un motor distribuido solo como binario de Linux (wheels de PyTorch, contenedores) **no** funciona: hay que compilarlo.

## Probar en GPU

Primero `tools/cuda-llama.sh ops` (o la verificación contra CPU de tu motor). No lanzar dos pruebas de GPU a la vez. Si aparece un Xid (`log show --last boot | grep Xid`), parar.

## PolyStrata

Pendiente: se rellenará cuando el puerto a Mac Intel funcione.
