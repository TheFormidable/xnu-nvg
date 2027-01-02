# El compilador de CUDA para Mac, por dentro

NVIDIA no publica `nvcc` para macOS. El de xnu-nvg es clang (LLVM) contra las cabeceras y las librerías de CUDA 12.9 de NVIDIA, y entiende las opciones de `nvcc`. Aquí está qué hace, en qué se diferencia del de NVIDIA y cómo se ha medido. **Para usarlo no hace falta leer esto**: la guía es [OTROS-MOTORES.md](OTROS-MOTORES.md).

## Qué hay en el árbol

`tools/xnvg-cuda setup` monta el toolkit en `vendor-local/cuda-sdk` del clon:

- `bin/nvcc`: el compilador, con las opciones y las respuestas de `nvcc`. Por dentro es `bin/nvg-cuda-clang++`, que llama al clang del árbol.
- `bin/ptxas` y `bin/fatbinary`: el compilador de PTX y el empaquetador de NVIDIA (`libnvidia-ptxjitcompiler` y `libnvfatbin`), con los nombres de siempre.
- `bin/nvidia-smi`: el estado de la tarjeta, con las opciones que otros programas le piden.
- `include/`: las cabeceras de CUDA 12.9. `lib/` y `lib64/`: nuestras `.dylib`; detrás de cada una está la librería de NVIDIA para Linux, sin modificar.
- `toolchain.cmake`: para usar el árbol sin instalarlo.

## Qué pone en el sistema

`tools/xnvg-cuda instalar` (y el instalador de xnu-nvg, con `tools/cuda-sistema.sh`) deja tres cosas:

- `/Library/GPUBundles/xnu-nvg-cuda`: una copia de lo que abre un programa, que es nuestras librerías (`lib/` y `runtime/`) y las de NVIDIA (`vendor-local/`). Es de root, vale para todos los usuarios del Mac y no necesita el clon. Está en `/Library` porque macOS deja leer ahí a las apps aisladas (*sandbox*), y no en la carpeta de una persona. En APFS no ocupa más disco.
- `/usr/local/cuda`: una carpeta de enlaces, con `bin`, `include` y lo demás del clon, y con `lib` de esa copia. Además, `/usr/local/bin/nvidia-smi` y los nombres de las librerías en `/usr/local/lib`.
- `/etc/paths.d/xnu-nvg-cuda`: pone `/usr/local/cuda/bin` en el PATH de cada Terminal nueva, para `nvcc`. En `/usr/local/bin` no se pone: el CMake antiguo, muchos `Makefile` y Python deducen la carpeta de CUDA de la de `nvcc`. En un trabajo de GitHub, `instalar` lo añade al PATH de los pasos siguientes.

Cada librería de la copia lleva escrito dónde está: `/usr/local/cuda/lib/libcudart.12.dylib`. Es lo que apunta en su interior el programa que se enlaza con ella, y por eso no hace falta `rpath`. Las del clon no cambian: por su propia ruta, el árbol se usa como si no estuviera instalado. Tras otro `setup` que compile algo nuevo, otro `instalar` lo lleva a la copia; `setup` avisa si hace falta.

## Usarlo sin instalarlo

Para empaquetar un motor, o si ese Mac tiene ya otro CUDA en `/usr/local/cuda`:

| Tu proyecto usa | Orden |
| --- | --- |
| CMake | `~/xnu-nvg/tools/xnvg-cuda cmake -B build …` y `~/xnu-nvg/tools/xnvg-cuda cmake --build build -j 8`; o tu cmake con `-DCMAKE_TOOLCHAIN_FILE=~/xnu-nvg/vendor-local/cuda-sdk/toolchain.cmake` |
| Makefile | `eval "$(~/xnu-nvg/tools/xnvg-cuda env)"` y luego `make` |
| Un archivo suelto | `~/xnu-nvg/tools/xnvg-cuda c++ -O2 programa.cu -o programa -lcudart` |

- Lo compilado así busca las librerías en la carpeta `build/` de ese clon (un `rpath`), y sin nombrar arquitectura CMake compila para la tarjeta de ese Mac (sm_90 en una RTX 50); si no hay tarjeta, para sm_75, que vale en todas.
- Todo queda dentro del clon: lo descargado, en `vendor-local/`; nuestras librerías, en `build/`. Para guardarlo en otro disco, `export NVG_VENDOR_ROOT=/ruta` antes del primer `setup`.
- Tras actualizar el clon (`git pull`), otro `setup` vuelve a montar el árbol y compila otra vez nuestro cargador solo si han cambiado sus fuentes.
- Lo normal es un `vendor-local` por clon. Si varios comparten uno, el árbol sirve al último que hizo `setup`, que lo avisa.

## Qué clang

| `NVG_CUDA_LLVM`, en `setup` | Qué es | Descarga | Escribe |
| --- | --- | --- | --- |
| sin nombrar: `23.1.7` | El de conda-forge: 13 paquetes, cada uno con su SHA-256. LLVM no publica binario de esa versión para Mac Intel | 90 MB | Hasta sm_120a y sm_121, PTX 8.8. El único con las funciones `__nv_atomic_*`, los grupos de bloques y la raíz cuadrada exacta |
| `20.1.7` | El último binario oficial de LLVM para Mac Intel | 1,5 GB | sm_100, sm_120 y sm_120a. PTX 8.7. **Sin validar en la tarjeta** |
| `19.1.7` | Binario oficial. El primero que se validó en la tarjeta | 1,3 GB | Hasta sm_90. PTX 8.5 |

El árbol guarda la elección: otro `setup` sin la variable la mantiene.

## Arquitecturas

- **Sin nombrar ninguna** se compila para sm_75, como hace `nvcc`: PTX que el driver convierte en código de la tarjeta la primera vez que lo carga, y guarda en su caché (`~/.nv`). El PTX de una arquitectura sirve para esa y las posteriores, no para las anteriores.
- El compilador de PTX del driver 620.85.02 acepta sm_75, 80, 86 a 90, 100, 103, 107, 110, 120 y 121, y las variantes `a` y `f` de las últimas. Las anteriores a sm_75 se compilan como sm_75, con un aviso. sm_101 y sm_107, que el driver o clang no conocen, pasan a la anterior que sí (sm_100 y sm_103), con otro aviso.
- `native` es la de la tarjeta de ese Mac. Sin tarjeta, CMake se para y el mensaje pide que se nombre una; `nvcc -arch=native`, suelto, compila para sm_75 y lo dice.
- `NN-real` pide a CMake solo el binario, sin PTX. Aquí el PTX se queda siempre: una tarjeta más nueva no podría usar otra cosa.
- El PTX que escribe clang llega a la versión 8.8. Lo que pida PTX 9.x (por ejemplo `cvt.rn.bf16x2.e2m1x2`, que pide la 9.2) no compila así.
- Qué lleva un programa: `strings -a libmotor.dylib | grep '^\.target'`. Qué corre de verdad: con `CUDA_DISABLE_PTX_JIT=1` delante, el driver de NVIDIA no compila PTX. Si así funciona, es su código propio; si no, acaba con el error 223.

### Lo medido con código propio para la serie RTX 50

- **Estado (23-dic-2026).** En el Mac con la RTX 5050, el ejemplo compilado para sm_120a con clang 23.1.7 lleva código sm_120 y su PTX, y **pasa en la tarjeta**: 1 048 576 valores iguales a los de la CPU. Lo que corre es ese código: con `CUDA_DISABLE_PTX_JIT=1` pasa igual, y el mismo ejemplo compilado para sm_90 es rechazado con el error 223. Además, la caché de núcleos compilados del driver (`~/.nv`) ganó un archivo la primera vez que se ejecutó el de sm_90 y ninguno con el de sm_120a. Una corrida de cada caso, sin Xid. En un ejemplo tan pequeño no se nota en el tiempo (1,2 a 1,4 s todos).
- **Un motor entero.** llama.cpp sin modificar (`b4db4ebf`), compilado para sm_120a con ese clang en el mismo Mac (`-DCMAKE_CUDA_ARCHITECTURES=120`; 19 min con 3 trabajos): sus 166 archivos de tarjeta llevan código sm_120 y su PTX (versión 8.8, sm_120a). En la RTX 5050, con `CUDA_DISABLE_PTX_JIT=1`, `test-backend-ops` da 24 832 de 24 832 (8,5 min) y Qwen3.5-9B Q4_K_M genera con 31 de 33 capas a 37,5 t/s. Ningún Xid. Una corrida.
- **Qué se gana: el primer arranque.** El llama.cpp de sm_90, con la caché de núcleos vacía (`CUDA_CACHE_PATH=una-carpeta-nueva` delante del programa), tardó 62,4 s en la primera evaluación (los 10 tokens de la pregunta) y 69,8 s en total; el driver dejó en esa carpeta 17 archivos (25 MB) de núcleos compilados. El de sm_120a, que no compila nada (`CUDA_DISABLE_PTX_JIT=1`), 0,12 s y 6,6 s con la misma pregunta. Esa espera es la de la primera vez que el driver ve esos núcleos; después los toma de su caché (`~/.nv`). Una corrida de cada caso, y la de sm_90 fue con 33 capas en vez de 31 por un error del guion de prueba (la tarjeta quedó con 717 MiB libres): sus 17,3 t/s no sirven para comparar velocidades.
- **Al generar van igual.** Medido aparte (23-dic por la noche, ya con otros módulos del kernel nuestros): los dos programas alternados, tres veces cada uno, con las mismas 31 capas (`-ngl 31`; la tarjeta usó 5,3 GiB, como en la corrida anterior de 31 capas), 255 tokens y la caché caliente. El de sm_90 dio 39,00, 38,19 y 39,05 t/s; el de sm_120a, sin dejar compilar PTX, 39,21, 39,21 y 39,14. Con la caché ya caliente, la primera evaluación sigue siendo algo más corta con sm_120a: de 0,09 a 0,17 s, frente a 0,25 a 0,26 s. Cada programa repite su texto exacto, pero los dos textos no son iguales entre sí: son dos compilaciones del mismo código y no dan los mismos decimales. Ningún Xid.
- En el Mac de GitHub pasan, con clang 23.1.7 y con clang 20.1.7, `setup`, el ejemplo para sm_120a y llama.cpp sin modificar para sm_120 (38 y 41 min). En la nube (Linux, con el compilador de NVIDIA) compilan también, con clang 20.1.7, el ejemplo para sm_120a y la parte de tarjeta de llama.cpp. **No validado físicamente:** lo hecho con clang 20.1.7 no se ha ejecutado en la tarjeta.

## Qué hace por dentro

Lo que `bin/nvcc` añade a la orden de clang, y por qué. El propio guion lo cuenta con más detalle: [`nvg-cuda-clang++`](../native/cuda/tools/nvg-cuda-clang++).

| Síntoma o causa | Arreglo |
| --- | --- |
| El clang de Apple no escribe código para tarjetas NVIDIA | El de LLVM, con `-x cuda`; `bin/ptxas` y `bin/fatbinary` llaman a las librerías de NVIDIA |
| clang 20 y posteriores no guardan el PTX junto al binario, y clang 23 enlaza el código de tarjeta con `nvlink`, que no existe en macOS | `--no-offload-new-driver`, y se quita el `--offload-link` que CMake 4 añade al enlazar |
| Una orden sin `-O` dejaba sin optimizar también el código de tarjeta: clang tiene un solo nivel para los dos lados. `nvcc` optimiza siempre el de tarjeta, salvo con `-G` | `-Xarch_device -O3` (31-dic) |
| clang rechaza libc++, y toma la versión del SDK de macOS como versión de CUDA | `-D_ALLOW_UNSUPPORTED_LIBCPP` y `-Xclang -target-sdk-version=12.5` |
| `__signbitd` declarado dos veces (SDK de macOS y clang) | Nuestro `math.h`, en `nvg-compat` |
| `nvcc main.cpp nucleos.cu` trataba los dos archivos como CUDA, y en macOS `main.cpp` no compilaba | Cada archivo de C o C++ de la orden se compila aparte, como tal, que es lo que hace `nvcc` (31-dic) |
| El código de procesador elige rutas según la arquitectura y no la ve | `-D__CUDA_ARCH_LIST__=…`, como hace `nvcc` |
| Xid 13 «Illegal Instruction Parameter» en `__reduce_*_sync`: hasta clang 20, su cabecera cambia de orden el valor y la máscara | `nvg_cuda_clang_fix.h`, incluida siempre |
| `__nv_atomic_*` están dentro de `nvcc` y en ninguna cabecera | La misma cabecera las define, con clang 23: cada orden y cada alcance, como los escribe `nvcc` 12.9.86 (31-dic) |
| clang no trae todas las funciones que `nvcc` da a un núcleo: `nan`, `nanf`, `__isGridConstant`, `__nv_bswap*`, `__nv_aligned_device_malloc`, `atomicCAS` y `atomicExch` de 16 bytes (sm_90) y `__fadd2_*`, `__fmul2_*` y `__ffma2_*` (sm_100). Y `new` pide su cabecera | La misma cabecera las define (1-ene) |
| `atomicAdd` y las demás que no dicen para quién: `nvcc` las hace atómicas para la tarjeta, y clang 23 para todo el sistema, que es otra instrucción | `nvg_cuda_before.h`, leída antes que la cabecera de clang (1-ene) |
| Al compilar para la tarjeta, clang daba por error que una función del procesador llame a una de la tarjeta (las macros de ggml que miran `__CUDA_ARCH__`); `nvcc` ahí no la mira | `-fgpu-defer-diag` (1-ene) |
| clang escribe para la tarjeta toda constante a la vista de otros archivos, también una tabla con funciones del procesador, y el compilador de NVIDIA se para en ella | `bin/ptxas` y `bin/fatbinary` la quitan del texto si la tarjeta no la usa, como `nvcc` (1-ene) |
| clang escribe el PTX en un archivo nuevo, y quien tenía abierto el que nombró no ve nada | `-ptx` escribe en ese mismo archivo, como `nvcc` (1-ene) |
| Hay programas que leen `nvcc --version` contando líneas (`cudarc`, la biblioteca de CUDA de Rust) | Las mismas cinco líneas que el de NVIDIA, con la versión en la cuarta (1-ene) |
| Un núcleo con `__cluster_dims__` se lanzaría con grupos de un bloque: clang no lleva esa orden al código de tarjeta | La misma cabecera lo convierte en un error al compilar: [en el código](#en-el-código) |
| CMake elige el runtime estático, que no tenemos | Ese nombre (`libcudart_static`) lleva al compartido |
| El `ld` de Apple se cae con un código de tarjeta de más de 256 MB | Ese código va en un segmento propio |

## Diferencias entre `nvcc` y clang

`nvcc --help` lista lo que se acepta. Lo que no es una traducción directa:

| Opción de `nvcc` | Aquí |
| --- | --- |
| `-use_fast_math` | Lo que hace con ella el compilador de NVIDIA, y solo en el código de tarjeta: denormales a cero, división y raíz cuadrada aproximadas, y la versión rápida de once funciones de precisión simple. **No** es el `-ffast-math` de clang, que además reordena sumas ([coma flotante](#coma-flotante)) |
| `-ftz`, `-prec-div`, `-prec-sqrt` | Cada una por separado, como en `nvcc` |
| `--fmad=false` | Ninguna multiplicación se junta con una suma si el código no lo escribe. Sin ella se juntan donde las junta `nvcc` ([coma flotante](#coma-flotante)) |
| `-extended-lambda`, `-expt-relaxed-constexpr` | No hacen falta: clang siempre los admite |
| `-arch`, `-code`, `-gencode`, `all`, `all-major`, `native` | Las mismas; las tarjetas anteriores a sm_75 pasan a sm_75 |
| `-ptx`, `-cubin`, `-fatbin`, `-lib` | Lo mismo que `nvcc` |
| `-Xcompiler`, `-Xlinker`, `-Xptxas` | Se parten por comas y espacios, con las comillas y las barras de `nvcc` |
| `-E` | El texto que lee la tarjeta con la primera arquitectura, como `nvcc`. Detrás, dentro de un `#if 0`, lo que leen las demás y el procesador: así ccache y sccache ven cualquier cambio |
| `-M`, `-MM` | Una lista, como la de `nvcc`, con los archivos de la tarjeta y los del procesador. `-MD` y `-MMD` al compilar dan solo los del procesador: si cambias una cabecera que solo incluye el código de tarjeta, recompila a mano |
| `-ccbin`, `-threads`, `-lineinfo`, `-diag-suppress`, `-compress-mode`… | Se aceptan y no hacen nada: son del trabajo interno de `nvcc` |
| `-rdc=true`, `-dc`, `-dlink`, `-ltoir` | Error que nombra la opción: necesitan `nvlink`, que NVIDIA no publica para macOS. **Pendiente**: la vía sería `libnvJitLink`, que sí tenemos |
| `-optix-ir`, `-cuda`, `-run`, `-clean` | Error que nombra la opción |

### En el código

- `__cluster_dims__(x, y, z)` en un núcleo (grupos de bloques, de sm_90 en adelante): **no compila**, y el mensaje dice por qué. **Pendiente.** clang no lleva esa orden al código de tarjeta: el 19 y el 20 no la conocen, y el 23.1.7 la acepta y no escribe nada, sin avisar. Mientras tanto, la forma del grupo se da al lanzar, y se dice con `-DNVG_CUDA_CLUSTER_DIMS_AT_LAUNCH` al compilar (la declaración queda entonces como está):

  ```cpp
  cudaLaunchAttribute at[1];
  at[0].id = cudaLaunchAttributeClusterDimension;
  at[0].val.clusterDim.x = 2; at[0].val.clusterDim.y = 1; at[0].val.clusterDim.z = 1;
  cudaLaunchConfig_t cfg = {};
  cfg.gridDim = grid; cfg.blockDim = block; cfg.attrs = at; cfg.numAttrs = 1;
  cudaLaunchKernelEx(&cfg, nucleo, argumentos...);
  ```

  En la RTX 5050 (23-dic, una corrida, clang 23.1.7) funcionó con dos núcleos de [Basalt](BASALT.md): uno que sin la forma del grupo daba Xid 13 pasa así su prueba contra la referencia, y el otro termina bien.
- De las funciones que las cabeceras de NVIDIA dan a la tarjeta (1323 formas para sm_75 y 1382 para sm_120, sin contar las internas ni `all`, `any` y `ballot`, que `nvcc` tampoco acepta desde sm_70) falta una: `tex2Dgather` con un `bool *` al final, la que dice si cada punto de una textura dispersa está en memoria. clang no la tiene. Comparadas una a una con `nvcc` 12.9.86 el 1-ene-2027, sin tarjeta. En la tarjeta, las que escribe nuestra cabecera: bien (RTX 5050, 1-ene-2027, `sdk_feat_gpu given`) (`build/sdk_feat_gpu given` lo comprueba).
- `p = {a, b}`, con `p` de tipo `half2` y dos `float`: `nvcc` lo acepta, pero no es C++ estándar, y clang y GCC lo rechazan por ambiguo. `p = half2(a, b)` vale en todos. Visto en el ggml de septiembre de 2025; el de ahora ya no lo escribe así.
- PTX escrito a mano (`asm`): un `%` que no marca un operando se escribe `%%` (`%%globaltimer`). `nvcc` acepta también `%globaltimer`; clang no.
- Un operando de `asm` que sea una variable local `constexpr`: clang 23.1.7 puede rechazarlo («reference to local variable … declared in enclosing function»). Con una variable normal compila. Visto al compilar Basalt; en un ejemplo pequeño no se ha reproducido.
- `__nv_atomic_*`: comparadas con `nvcc` 12.9.86 en 1211 núcleos para sm_90 y para sm_120 (31-dic, sin tarjeta), con el mismo orden y el mismo alcance en todas menos tres casos, los tres correctos y escritos de otra manera: el intercambio condicional de 2 bytes, las barreras que no son secuenciales y la lectura y escritura de 128 bits. **En la tarjeta: no verificado.**
- Con clang 19 y 20, además: `__shared__ alignas(N)` se escribe `__attribute__((aligned(N)))`, y faltan `__ldcs`, `__ldcg`, `__stcs`, `__stwt` y los grupos de bloques (`cooperative_groups::this_cluster`). El 23.1.7 los tiene.
- CMake dice que el compilador es Clang 23.1.7 y el toolkit, 12.9.79. Para saber la versión de CUDA, `CUDAToolkit_VERSION`, no `CMAKE_CUDA_COMPILER_VERSION`.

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

Con la herramienta de ahora la prueba pasa entera con los dos compiladores (27 comprobaciones con el 19.1.7 y 28 con el 23.1.7), y el [proyecto de ejemplo](../native/cuda/example) también pasa en la tarjeta con el árbol montado de nuevo.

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

**Validado en la tarjeta con un motor entero (25-dic):** llama.cpp `b4db4ebf`, sin modificar, recompilado con la traducción nueva, las funciones rápidas y el cambio de las fusiones, pasa `test-backend-ops` entero (24 832 de 24 832) y genera a la misma velocidad que el compilado con la traducción anterior ([la comparación](#comparar-dos-compilaciones-en-la-tarjeta)). Compilados así, además, llama.cpp `b13705` y Basalt `354283a` generan texto (25-dic, una corrida de cada uno, [la guía](OTROS-MOTORES.md#los-cinco-motores-de-un-vistazo-25-dic-2026)), y de tres pruebas de núcleos de Basalt lanzadas el 24-dic, dos que fallaban pasan sin ninguna diferencia ([Basalt](BASALT.md)). **No verificado:** que el texto que escribe un motor compilado así sea el que escribiría compilado con `nvcc`; el llama.cpp de antes y el nuevo escriben textos distintos. Strata y PolyStrata siguen con la traducción anterior, la de su propio guion. Tampoco se ha lanzado en la tarjeta la prueba del 24-dic con clang 20.1.7, que no está en ese Mac; sin tarjeta pasa, y ahí comprueba que escribe las mismas operaciones.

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

## Comparar dos compilaciones en la tarjeta

Cuando cambia cómo se compila CUDA aquí (otro clang, sm_120a en vez de sm_90, o un cambio de la herramienta), [`tools/llama-comparar.sh`](../tools/llama-comparar.sh) compara la compilación de antes con la nueva, las dos del mismo llama.cpp y en una misma carpeta, junto al clon de xnu-nvg:

```sh
CARPETA/xnu-nvg/tools/llama-comparar.sh build build-nueva      # con llama.cpp en CARPETA/llama.cpp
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
- **El texto sí.** Los dos responden bien a la pregunta y se separan en la segunda palabra de la respuesta: «A GPU (Graphics Processing Unit) is…» frente a «A Graphics Processing Unit (GPU) is…». Con temperatura 0 el modelo escribe siempre la palabra más probable, y cuando dos están casi empatadas basta una diferencia en los últimos decimales para que gane la otra. Es lo que cabe esperar cuando cambian los redondeos ([coma flotante](#coma-flotante)), y lo mismo pasó entre el código sm_90 y el sm_120a ([arriba](#lo-medido-con-código-propio-para-la-serie-rtx-50)). **No verificado:** que la causa sea esa, porque no se midieron las probabilidades, y cuál de los dos textos escribiría llama.cpp compilado con `nvcc`.
- Ningún Xid durante la comparación. En una corrida de cada lado la memoria libre apuntada antes fue de 1083 MiB en vez de 6261: otro motor tenía un modelo cargado en ese momento. La lectura se hace antes de esperar el turno de la tarjeta, y esas corridas cargaron las mismas 30 capas y dieron la misma velocidad.
- **Repetida en otro arranque** (reinicio28, 25-dic, con las mismas dos compilaciones): 35,40, 35,44 y 35,42 t/s con la traducción anterior y 35,45, 35,56 y 35,53 con la herramienta del 24-dic (medianas 35,42 y 35,53); `test-backend-ops` de la nueva, 24 832 de 24 832; cada una repite su texto y los dos textos siguen siendo distintos. Otra vez una lectura de memoria libre baja en cada lado (978 MiB), con las mismas 30 capas y la misma velocidad.
- Son dos comparaciones, en dos arranques, con un modelo. Otros modelos, y las 33 capas en la tarjeta: sin medir.

## Qué comprueba cada prueba

Ninguna necesita tarjeta, salvo donde se dice. Pasan en cada cambio en un Mac de GitHub ([`cuda-toolchain.yml`](../.github/workflows/cuda-toolchain.yml)):

| Prueba | Qué comprueba |
| --- | --- |
| `native/cuda/tools/test_cuda_driver.sh` | La traducción de cada opción de `nvcc` |
| `native/cuda/tools/test_device_code.sh` | Con el clang de verdad: el código de tarjeta sale optimizado se diga lo que se diga, las `__nv_atomic_*` con su orden y su alcance, y lo que es del procesador no se juzga al compilar para la tarjeta |
| `native/cuda/tools/test_device_api.py` | Con el clang de verdad, un núcleo por cada función que las cabeceras de NVIDIA dan a la tarjeta: compilan, no llaman a nada que no exista, las atómicas valen para quien dice `nvcc`, y el ensamblador de NVIDIA las acepta |
| `native/cuda/tools/test_fast_math.sh` | Lo de [coma flotante](#coma-flotante). Con `gpu` detrás, en la tarjeta |
| `native/cuda/tools/test_cluster_dims.sh` | Que `__cluster_dims__` no pase sin avisar |
| `tools/test_cuda_sistema.sh` | Poner y quitar CUDA de `/usr/local` sin tocar nada ajeno |
| `tools/test_xnvg_cuda.sh` | `xnvg-cuda` entero |
| [`cuda-estandar.yml`](../.github/workflows/cuda-estandar.yml) | En un Mac limpio con CUDA instalada: lo que encuentra un programa cualquiera; la muestra de la guía; y llama.cpp, Ollama, Strata y PolyStrata con el código de su autor |
| [`tools/probar-guia-cuda.sh`](../tools/probar-guia-cuda.sh) | Lo mismo en tu Mac, con la orden que da la guía para cada motor. Con `gpu`, además genera en la tarjeta |
