# Basalt en macOS Intel con nuestro CUDA: el caso completo

[Basalt](https://github.com/jesdga95/basalt) (licencia MIT) es un motor de inferencia escrito solo para las tarjetas RTX de la serie 50. Su autor lo publica para Linux y Windows, con CUDA 13 y el compilador de NVIDIA (`nvcc`); no tiene versión para macOS. Este documento cuenta entero cómo se llevó, el 23 y el 24 de diciembre de 2026, a un Mac Intel con una RTX 5050 de 8 GB y xnu-nvg: qué hubo que cambiar y en qué orden, qué falló y por qué, cómo se midió y qué queda abierto. Es el motor más exigente de los probados, y por eso el que más enseña a quien quiera portar otro.

- **El código portado** está en la rama [`macos-intel`](https://github.com/TheFormidable/basalt/tree/macos-intel) del fork (commit `c718605c`, sobre el commit `f570e79` de Basalt, algo posterior a su versión 0.11.0). Su página [`docs/macos.md`](https://github.com/TheFormidable/basalt/blob/macos-intel/docs/macos.md) lista cada archivo cambiado. No es un puerto oficial ni se ha propuesto todavía al autor de Basalt: sus fallos no son cosa suya.
- **Puesto al día el 24-dic.** La rama [`macos-intel-354283a`](https://github.com/TheFormidable/basalt/tree/macos-intel-354283a) lleva el puerto sobre una versión más nueva de Basalt, y de ella sale un paquete ya compilado: [más abajo](#puesto-al-día-el-24-dic-la-versión-354283a). El resto de este documento cuenta la primera versión.
- **El resumen**, junto a los demás motores, está en la [guía de motores](OTROS-MOTORES.md#basalt-experimental).
- **Estado: experimental.** Una sola máquina, una sola tarjeta y fallos abiertos, que se listan [al final](#lo-que-queda-abierto).

## En una página

| Pregunta | Respuesta (RTX 5050, macOS 15.8.3, driver de NVIDIA 620.85.02) |
| --- | --- |
| ¿Compila? | Sí, entero, con clang 23.1.7 y nuestro CUDA 12.9: los modelos `qwen4exp` y `gemma4`. La rama cambia o añade 51 archivos (650 líneas añadidas, contando su página de documentación) |
| ¿Genera? | Sí. Qwen4-35B-A3B en NVFP4, un archivo de 34,4 GB, en una tarjeta de 8 GB: 82, 157 y 82 tokens por segundo en conversación, JSON y prosa |
| ¿Y frente a otros motores? | Más rápido que Strata y PolyStrata con el mismo modelo, gastando más RAM: [tabla y límites](#basalt-strata-y-polystrata-con-el-mismo-modelo) |
| ¿Pasa sus pruebas? | Las 8 de su capa de macOS, sí. De 9 pruebas de núcleos lanzadas, 6 dan el resultado exacto; con una opción de compilación, 7 |
| ¿Errores de tarjeta? | Un Xid 13, por los grupos de bloques, ya arreglado. Ninguno desde entonces |
| ¿Qué hubo que arreglar en xnu-nvg? | Un cuelgue del escritorio al fijar mucha RAM (driver) y, en la herramienta de compilar, el código para sm_120, el aviso de `__cluster_dims__` y la traducción de `-use_fast_math` |

## Puesto al día el 24-dic: la versión `354283a`

El 24-dic-2026 el puerto se mezcló con la versión de Basalt de ese día (commit `354283a` de su autor). Queda en la rama [`macos-intel-354283a`](https://github.com/TheFormidable/basalt/tree/macos-intel-354283a) (commit `240bfedc4`), con 52 archivos distintos de los del original. La rama `macos-intel`, la de este documento, no se ha tocado.

Lo que hizo falta además de mezclar, en el orden en que salió al compilar en el Mac de GitHub:

| Arreglo | Archivo | Por qué |
| --- | --- | --- |
| `mincore` con otro tipo de puntero (`char*`) | `src/platform/memory_advise.cpp` | Así la declara macOS |
| Sin `linux/ioprio.h` | `src/platform/system.cpp` | macOS no tiene esa cabecera ni la llamada que se usa con ella |
| La memoria del proceso | `src/platform/system.cpp` | La versión nueva quitó un campo (`commit_mib`) que la parte de macOS seguía rellenando. La memoria comprimida de macOS se cuenta como intercambiada |
| Una lectura escrita en PTX | `src/models/qwen4exp/kernels/hc_fused_kernel.cuh` | `nvcc` usa ahí `__nv_atomic_load_n`, que clang no tiene. Es el mismo caso que `__nv_atomic_fetch_add` en la primera versión |

Salieron de uno en uno, en seis corridas del Mac de GitHub: las cinco primeras fallaron, las dos primeras por la receta (faltaba el toolkit en el `PATH`, y Xcode 26). Desde la quinta se compila con `-k`, que sigue tras un error y los enseña todos en una pasada.

**Cómo se compila ahora.** En el Mac de GitHub, sin tarjeta ([`motores-actualizar.yml`](../.github/workflows/motores-actualizar.yml)): clang 23.1.7, sm_120, Xcode 26 y las mismas órdenes de [«Cómo repetirlo»](#cómo-repetirlo), con `-DBUILD_TESTING=OFF`. Tarda 38 min con la preparación. Hace falta Xcode 26 porque el código usa `std::jthread`, que la biblioteca de C++ del Xcode 16 no trae. De ahí salen `basalt` y `basalt-bench`; el workflow de la rama `paquete-mac` del fork los empaqueta con los perfiles de `data/profiles`, que el motor necesita y que al primer paquete le faltaban, y sube `basalt-macos-x86_64.tar.gz` a la [*Release* `mac-intel-0.1`](https://github.com/TheFormidable/basalt/releases/tag/mac-intel-0.1) del fork, pública desde el 25-dic. El servidor es Python y se usa el del código de la rama.

**En la RTX 5050 (25-dic, sin errores de la tarjeta).** El motor del paquete publicado, que encuentra solo los perfiles que trae, generó con Qwen4-35B-A3B en NVFP4 a 52,4 t/s en la primera petición y a 74,1 en la segunda, a través del servidor (`python -m serve.server --engine-bin .../bin/basalt --kv int8 --vram-reserve-mib 700 --max-context 8192`). El primer paquete, al que le faltaban, había cargado ese modelo (20 GiB en 20,6 s) y generado a 50,3 t/s en la primera pasada y a 80,1 en la segunda con el perfil de expertos del código (`--expert-profile`). Una corrida de cada uno.

Qué cambia respecto a lo que cuenta el resto del documento:

- Esta vez corrió en la tarjeta lo que sale de la rama **tal como está publicada**, compilado fuera del Mac de pruebas.
- Se compiló con la herramienta del 24-dic, la que junta multiplicaciones y sumas donde `nvcc` ([coma flotante](#coma-flotante-lo-que-enseñó-basalt)).
- La cifra no es comparable con las de [«Resultados»](#resultados): es otra versión de Basalt, otra pregunta y una sola corrida.

**No verificado** con esta versión: generar sin el perfil de expertos, `basalt-bench`, las pruebas de núcleos, la lectura del texto que escribe, y `gemma4` (solo compila).

## Qué hace falta

- Un Mac Intel con xnu-nvg instalado y una RTX de la serie 50: Basalt solo tiene código para sm_120. Solo se ha probado la RTX 5050.
- Nuestros módulos del kernel con el arreglo `8e806771`. Sin él, cargar el modelo cuelga el escritorio ([más abajo](#3-ejecutar)).
- clang 23.1.7, que instala `xnvg-cuda setup` con `NVG_CUDA_LLVM=23.1.7`. Con el 19.1.7 y el 20.1.7 no compila.
- Para Qwen4-35B-A3B en NVFP4: 34,4 GB de disco, unos 19 GiB de RAM libres y 5,5 GiB libres en la tarjeta.

## Cómo repetirlo

```sh
git clone -b claude/nvga-24H241 https://github.com/TheFormidable/xnu-nvg
git clone -b macos-intel https://github.com/TheFormidable/basalt
NVG_TOOLKIT_NO_EXTRAS=1 NVG_CUDA_LLVM=23.1.7 xnu-nvg/tools/xnvg-cuda setup
xnu-nvg/tools/xnvg-cuda cmake -S basalt -B basalt/build -DCMAKE_BUILD_TYPE=Release -DCMAKE_CUDA_ARCHITECTURES=120 \
  "-DBASALT_MODELS=qwen4exp;gemma4" -DBASALT_PYTHON_ENV=OFF -DBUILD_TESTING=ON \
  -DCMAKE_CUDA_FLAGS=-DNVG_CUDA_CLUSTER_DIMS_AT_LAUNCH
xnu-nvg/tools/xnvg-cuda cmake --build basalt/build -j 4 --target basalt basalt-bench     # los deja en basalt/bin
```

En el Mac tardó unos 32 minutos con 4 trabajos. Dos avisos:

- `-DNVG_CUDA_CLUSTER_DIMS_AT_LAUNCH` es una promesa: le dice a la herramienta que la forma de cada grupo de bloques se da al lanzar el núcleo. En esta rama es verdad para los modelos `qwen4exp` y `gemma4`. **No** lo es para `mistral5`, `inkling2` ni `deepseek41`: sus núcleos con grupos no están arreglados y leerían fuera de su memoria. No los compiles con esa opción.
- Lo que se ejecutó en el Mac fue este mismo código antes de ordenarlo en los seis commits de la rama, y con la herramienta en el commit `526102af` de xnu-nvg, anterior al aviso de `__cluster_dims__` y al cambio de [coma flotante](CUDA-COMPILADOR.md#coma-flotante). La rama, tal como está publicada y con la herramienta de hoy, **no está validada físicamente**: en la nube (Linux, clang 23.1.7) se compilaron así los tres archivos que tienen grupos.

Para ejecutarlo, desde la carpeta `basalt`, con un Python 3.12 que tenga los paquetes de su `pyproject.toml`:

```sh
../xnu-nvg/tools/xnvg-cuda gpu -t 3600 python -m serve.server --port 8080 --model MODELO.basalt --engine-bin bin/basalt \
  --gpu 0 --kv int8 --vram-reserve-mib 700 --max-context 8192
```

`xnvg-cuda gpu` toma el turno de la tarjeta, para el programa pasados los segundos de `-t` y, al acabar, mira si la tarjeta dio algún error (Xid). Hasta `basalt --version` abre la tarjeta: lánzalo siempre así.

## Cómo se adaptó, paso a paso

Se hizo en tres tandas: primero compilar en la nube (Linux, con el mismo clang y el mismo CUDA 12.9 que el Mac, para ver los errores de clang sin gastar tiempo del Mac), luego compilar en el Mac y por último ejecutar. Este es el orden en que salieron los problemas. Los mensajes entre comillas son los literales.

### 1. Compilar en la nube

| Nº | Qué salió | Por qué | Qué se hizo |
| --- | --- | --- | --- |
| 1 | `clang++: error: unknown argument: '--use_fast_math'` | Es una opción de `nvcc`. Basalt la pone en una veintena de archivos | Nada en Basalt: la traduce `xnvg-cuda` (y desde el 24-dic la traduce [bien](#coma-flotante-lo-que-enseñó-basalt)) |
| 2 | `error: reference to local variable 'kUnitScale8' declared in enclosing function 'mma_fp8_e4m3'` | Una constante local `constexpr` usada como operando de PTX escrito a mano (`asm`) dentro de una lambda. `nvcc` lo acepta; clang 23.1.7, no | Variables normales en vez de `constexpr` (9 archivos), y la lambda las captura (`[=]`) |
| 3 | `error: invalid % escape in inline assembly string` | `asm("mov.u64 %0, %globaltimer;")`: para clang, un `%` que no marca un operando se escribe `%%` | `%%globaltimer` |
| 4 | `__nv_atomic_fetch_add` no existe | Los `__nv_atomic_*` son funciones internas de `nvcc` | La misma operación atómica, escrita en PTX: `atom.acq_rel.gpu.global.add.s32` |
| 5 | `atomic_ref.h: error: cannot initialize a parameter of type 'unsigned int *' with an lvalue of type 'const unsigned int *'` | La biblioteca de C++ de macOS (libc++) no admite `std::atomic_ref` sobre un dato `const`; la de GCC, sí | `const_cast` en los tres sitios que solo leen |
| 6 | `error: no matching function for call to 'cudaGraphAddNode'` | Basalt está escrito para CUDA 13; en CUDA 12 esa función no lleva el argumento de datos de arista. Lo mismo con `cudaMemcpyBatchAsync` | Las dos formas, tras `#if CUDART_VERSION >= 13000`. De CUDA 13 no hizo falta nada más: al arrancar dice `CUDA driver 13.5 / runtime 12.9` |
| 7 | Con clang 20.1.7 no compila `gdn_window.cu` | Usa grupos de bloques (`cooperative_groups::this_cluster`), que para clang 20 no existen | clang 23.1.7. Hubo que enseñar a `xnvg-cuda` a montar su árbol con ese clang y a compilar para sm_120 ([guía](CUDA-COMPILADOR.md#lo-medido-con-código-propio-para-la-serie-rtx-50)) |
| 8 | CMake: pide el runtime estático de CUDA, comprueba `nvcc --version` y una prueba usa `--wrap`, del enlazador de GNU | Nuestro árbol solo trae el runtime compartido, el compilador es clang y el enlazador es el de Apple | `CUDA::cudart` en macOS, sin esa comprobación, la ruta de cuBLAS por `rpath` y esa prueba fuera |

### 2. Compilar en el Mac

Antes de nada se escribió la **capa de macOS** de Basalt. El motor separa en `src/platform/` todo lo que le pide al sistema, y solo trae las versiones de Linux y Windows. Son unas 300 líneas:

| Pieza | En Linux | En macOS |
| --- | --- | --- |
| Procesador | `/proc`, `/sys`, hilos atados a núcleos | `sysctl` (`hw.physicalcpu`, `hw.logicalcpu`). macOS no deja atar un hilo a un núcleo: se arranca un hilo por núcleo físico y los coloca el sistema. La prioridad se baja por hilo (`QOS_CLASS_UTILITY`) |
| RAM disponible | `/proc/meminfo`, cgroups | `host_statistics64`: páginas libres, de archivo y purgables. Es lo que macOS da sin comprimir ni mandar nada al disco |
| Fijar memoria (`mlock`) | Error `ENOMEM` al llegar al límite | macOS da `EAGAIN`: se traduce |
| Páginas grandes | Transparentes (`MADV_HUGEPAGE`) | No hay: páginas de 4 KB |
| Leer archivos sin caché | `O_DIRECT` al abrir | `F_NOCACHE` y `F_RDAHEAD` a cero, por descriptor y después de abrir |
| Avisar de lo que se va a leer | `posix_fadvise` | `F_RDADVISE` |
| Tuberías y procesos | `pipe2(O_CLOEXEC)` | `pipe` y `FD_CLOEXEC` |
| Librerías dinámicas | `libX.so.N`, `dlinfo` | `@rpath/libX.dylib`; la ruta de una ya cargada se busca entre las imágenes de `dyld` |
| Ruta del programa | `/proc/self/exe` | `_NSGetExecutablePath` |
| Memoria compartida entre procesos | `memfd` y sockets abstractos | No hay: cada proceso guarda su copia |
| Memoria del proceso | `/proc/self/status` | `task_info` |

Esta capa se compiló sola, con el clang de Apple, y pasó las ocho pruebas de CPU del propio Basalt (`platform_*_test`) antes de tocar la tarjeta.

Luego, al compilar el motor entero en el Mac, salieron cuatro cosas más:

| Nº | Qué salió | Por qué | Qué se hizo |
| --- | --- | --- | --- |
| 9 | `std::min` y `std::max` con dos tipos distintos | En macOS `size_t` no es el mismo tipo que en Linux | El tipo, escrito (`std::min<uintptr_t>(...)`) |
| 10 | `std::from_chars` con decimales pide macOS 26 | La libc++ del sistema aún no lo trae | `strtod`, rechazando lo mismo |
| 11 | `std::atomic<std::shared_ptr<T>>` no existe | libc++ no lo tiene | Un sustituto con un `mutex`, solo bajo libc++ |
| 12 | `tools/vision` pedía `cudart_static` | No existe en macOS | `cudart` |

Con eso compiló entero: `basalt` (267 MB) y `basalt-bench`, con 136 módulos de PTX 8.8, 116 para sm_120 y 20 para sm_120a.

### 3. Ejecutar

Horas del 23-dic, en el reloj del Mac.

| Hora | Qué salió | Por qué | Qué se hizo |
| --- | --- | --- | --- |
| 18:24 | **Genera.** Texto correcto con Qwen4-35B-A3B, a 32 y 22 tokens por segundo | | Primera corrida con modelo |
| 18:24 | `--spec 0` rechazado | Este modelo pide adelantar 2 tokens o más | `--spec 2` |
| 18:25 | **El escritorio se colgó unos 40 s y macOS cerró la sesión** | Basalt fija en la RAM unos 15 GiB. Nuestro módulo del kernel preparaba esa memoria para la tarjeta página a página, recorriendo cada vez todo lo anterior (un coste que crece con el cuadrado del tamaño), y lo hacía con el cerrojo del gestor de NVIDIA tomado: más de un minuto. WindowServer necesita ese cerrojo para dibujar; su vigilante lo dio por colgado y lo reinició | Arreglo en el driver, no en Basalt: commit `8e806771`. Con él, fijar esa memoria tarda medio segundo |
| 18:41 | **Xid 13** en la prueba `dense_ops_parity` | Los núcleos declaran la forma de su grupo de bloques con `__cluster_dims__`. clang 23.1.7 acepta esa declaración y **no escribe nada** en el código de tarjeta, sin avisar. El núcleo se lanzaba con grupos de un bloque y leía memoria de bloques vecinos que no existían | La forma del grupo se da al lanzar (`cudaLaunchKernelEx` con `cudaLaunchAttributeClusterDimension`) en sus 6 núcleos con grupos, de 3 archivos. Validado a las 19:16. Y `xnvg-cuda` ya no compila un `__cluster_dims__` sin que se le diga que la forma va en el lanzamiento |
| 18:41 | `gqa_attn_parity` no coincide | Sus resultados guardados dependen del orden en que la biblioteca de GCC saca números al azar; libc++ saca cada pareja al revés | El orden de GCC, en la prueba. Solo arregló una de sus cuatro huellas: [las otras](#coma-flotante-lo-que-enseñó-basalt) |
| 19:30 | Reinicio con los módulos del kernel nuevos | Llevan el arreglo `8e806771` | Desde aquí, cargar el modelo no cuelga nada |
| 20:00 | La orden de un solo uso va a unos 20 tokens por segundo, con el borrador sin acertar (1 de 1090) | No es cosa del puerto. En Basalt esa orden (`basalt --tokens-file`) solo conecta uno de sus borradores, el MTP; el motor elige el otro, `dflash2`, cuando el modelo lo trae, y ese solo está conectado en el modo servidor | Medir y usar siempre por el servidor o por `basalt-bench` |
| 21:06 | Una segunda compilación, en otra carpeta, no arrancaba | El programa busca su carpeta `data/` junto a la carpeta `bin` | Dejarla ahí |

## Qué falló y por qué, en corto

| Fallo | Causa | De quién era | Estado |
| --- | --- | --- | --- |
| El escritorio se cuelga al cargar el modelo | Coste cuadrático al fijar 15 GiB, con un cerrojo que WindowServer necesita | Nuestro driver | Arreglado (`8e806771`) y validado: tres cargas seguidas sin ningún informe de fallo de WindowServer |
| Xid 13 en un núcleo con grupos de bloques | clang descarta `__cluster_dims__` sin avisar | clang, y nuestra herramienta por callar | Arreglado en la rama y en la herramienta (`36daf970`). Validado en dos núcleos |
| 20 tokens por segundo con la orden de un solo uso | Esa orden no conecta el borrador `dflash2` | Basalt | Es así también en Linux. Usar el servidor |
| Tres pruebas no dan el resultado exacto | El compilador junta multiplicaciones y sumas en sitios distintos que `nvcc` | clang | Una pasa con una opción; dos siguen abiertas. Desde el 24-dic la herramienta junta como `nvcc`; falta repetirlas con ella ([abajo](#coma-flotante-lo-que-enseñó-basalt)) |
| La misma pregunta da textos distintos | El motor mueve piezas del modelo entre la tarjeta y el procesador, que redondean distinto: lo documenta su autor | Basalt, por diseño (a Strata y PolyStrata les pasa igual) | Explicado; sin comprobar en el Mac con la colocación fijada ([abajo](#la-misma-pregunta-da-textos-distintos)) |

## Cómo se midió

Todo se lanzó con `xnvg-cuda gpu`, que toma el turno de la tarjeta, corta a los segundos que se le digan y mira si hubo Xid.

**Las pruebas de núcleos** son las del propio Basalt (`-DBUILD_TESTING=ON`): programas pequeños, sin modelo, que lanzan un núcleo con datos al azar y comparan con una referencia. Se lanzaron nueve, una a una, con un tope de 120 s cada una, parando al primer Xid.

**La medida propia de Basalt** es `basalt-bench`: arranca `basalt --serve` y le pasa tres preguntas que vienen con el motor, ya convertidas en tokens (`data/bench/conv.ids`, `struct.ids` y `prose.ids`):

```sh
bin/basalt-bench --model MODELO.basalt --gpu 0 --kv int8 --vram-reserve-mib 700 --max-context 16384 \
  -t conv,struct,prose -r 2 --seed 1 --logs registros
```

Por su cuenta, `basalt-bench` pide 1200 tokens con temperatura 0,6 en conversación y en prosa, y hasta 8192 con temperatura 0 en JSON.

**La comparación con Strata y PolyStrata** hace esas mismas tres preguntas a los tres motores, con un guion que actúa de cliente. Cada motor se arranca con **su propio servidor**, de uno en uno. Los tres servidores hablan la misma API (la de OpenAI), así que la petición es idéntica para todos:

| Nombre | Pregunta | Tokens de entrada |
| --- | --- | --- |
| `conv` | `Explain how a B-tree differs from an LSM tree, with a worked example of each. About 600 words.` | 49 |
| `struct` | `Output a JSON array of 200 objects, no prose, no fence. Keys in order: "id" (1..200), "name" ("item_"+id), "category" (cycle alpha,beta,gamma,delta), "value" (id*7), "active" (true if id even), "tags" (["t1","t2"]). Start with [ end with ].` | 109 |
| `prose` | `Write an essay on the Odyssey.` | 30 |

- **La petición:** un solo mensaje de usuario, 512 tokens de respuesta como mucho (`max_tokens`), temperatura 0 (`temperature`), sin razonamiento (`enable_thinking` apagado), sin reutilizar la pregunta anterior (`cache_prompt` apagado) y con la respuesta por trozos (`stream`), pidiendo al final la cuenta de tokens (`usage`).
- **La cifra:** los tokens generados menos uno, entre el tiempo que pasa del primer trozo con texto al último, medido en el cliente. El tiempo hasta el primer token queda fuera.
- **Las repeticiones:** por cada pregunta, una petición de calentamiento que no cuenta y tres que sí. Se da la mediana de las tres, con el mínimo y el máximo.
- **El servidor de Basalt:** `python -m serve.server --port PUERTO --model MODELO.basalt --engine-bin bin/basalt --gpu 0 --kv int8 --vram-reserve-mib 700 --max-context 8192 --prompt-cache 0`, con Python 3.12 y bajo `xnvg-cuda gpu -t 1500`. Los de Strata y PolyStrata, cada uno desde su carpeta, con el mismo contexto de 8192 tokens.
- **La vigilancia:** mientras un motor corre, el guion mira cada 2 s y lo corta si la RAM libre baja de 1,5 GiB, si el intercambio a disco crece 2 GiB, si WindowServer deja de ser el mismo proceso o si aparece un Xid. En la comparación que se da aquí no saltó: están las tres corridas de cada pregunta y de cada motor.
- **Lo que se apunta además:** el tiempo de carga, la RAM libre al empezar y en el peor momento, la memoria de tarjeta y el texto de cada respuesta.

Los tokens de entrada son 11 más que en `basalt-bench`, por la línea de sistema que añade la plantilla de conversación del servidor. Un primer intento de la comparación se descartó por eso: el guion esperaba 38 tokens, vio 49 y dio por malas las respuestas de Strata y PolyStrata.

El guion de la comparación no se publica: lleva las carpetas de aquel Mac y la forma de arrancar allí los otros dos motores. Con lo de arriba se puede repetir contra cualquier servidor que hable esa API.

## Resultados

Primera medida, con `basalt-bench` y dos repeticiones (23-dic, 20:00):

| Prueba | Tokens por segundo | Aciertos del borrador |
| --- | --- | --- |
| Conversación (`conv`) | 60 ± 11 | 58,7 % |
| JSON con estructura (`struct`) | 159 ± 6 | 93,2 % |
| Prosa (`prose`) | 68 ± 2 | 50,0 % |

Por el servidor, con el método de la comparación (20:45): **82,5, 157 y 81,7** tokens por segundo, con 31 s de carga del modelo, 5,2 GiB de tarjeta y la RAM libre bajando de 20,3 a 4,5 GiB. La tabla con Strata y PolyStrata, y todo lo que la limita, está [abajo](#basalt-strata-y-polystrata-con-el-mismo-modelo).

Las dos medidas no se contradicen. Las preguntas son las mismas, pero `basalt-bench` responde a la conversación y a la prosa con temperatura 0,6 y 1200 tokens, usa otro contexto y cuenta de otra forma. Y entre corridas iguales hay dispersión: una repetición posterior de la prosa dio 69,5 en vez de 82.

Ningún Xid en ninguna de estas corridas.

## Basalt, Strata y PolyStrata con el mismo modelo

El 23-dic-2026 se midieron los tres motores en la RTX 5050 (driver 620.85.02, 32 GB de RAM) con el mismo modelo, Qwen4-35B-A3B, y las mismas tres preguntas: una de conversación, una que pide JSON con estructura y una de prosa. Cada respuesta, de 512 tokens, con temperatura 0 y contexto de 8192 tokens. Cada motor se arrancó con su propio servidor, y los tres recibieron las mismas peticiones (hablan la misma API). Cada cifra es la mediana de tres corridas, tras una de calentamiento, en tokens por segundo contados desde el primer token:

| Motor | Conversación | JSON | Prosa | Carga del modelo | RAM libre al empezar y en el peor momento |
| --- | --- | --- | --- | --- | --- |
| Basalt, con su borrador (`dflash2`) | 82,5 | 157 | 81,7 | 31 s | 20,3 y 4,5 GiB |
| Strata, con su modelo de borrador (MTP) | 59,6 | 68,6 | 59,6 | 21 s | 16,0 y 8,1 GiB |
| PolyStrata, sin modelo de borrador | 64,6 | 51,6 | 65,7 | 26 s | 19,2 y 12,9 GiB |
| Strata, sin modelo de borrador | 48,9 | 62,5 | 54,7 | 18 s | 16,4 y 7,8 GiB |

Ningún Xid. Los cuatro usaron entre 5,2 y 5,5 GiB de la tarjeta. La tabla es la del informe de la prueba, contrastada con las corridas de los registros de cada motor en lo que estos enseñan. El método, con las tres preguntas y la forma de contar, está en [BASALT.md](#cómo-se-midió).

No es una comparación limpia. Hay que leerla con estos límites:

- **No es el mismo archivo de modelo.** Basalt usa el suyo en NVFP4 (34,4 GB). Strata y PolyStrata usan uno más comprimido, IQ2_XXS (archivos de 11 a 12 GB). Comprimir menos suele dar mejores respuestas y pide más memoria; aquí no se ha medido la calidad de las respuestas.
- **La memoria.** Basalt fue el que menos RAM libre dejó: 4,5 GiB. Al cargar avisó de que lo que necesita (19,8 GiB) no cabía entre la tarjeta y la RAM libres (19,6 GiB), y dejó 26 piezas del modelo (sus «expertos») para leerlas del disco. Además cada motor empezó con una cantidad distinta de RAM libre.
- **«Sin modelo de borrador» no es «sin adelantar».** Strata y PolyStrata adelantan tokens por su cuenta cuando el texto se repite, aunque no tengan cargado un modelo de borrador: en la pregunta de JSON acertaron 624 de 1030 y 719 de 1785. A Basalt no se le puede apagar el suyo con este modelo, y PolyStrata no tenía ninguno descargado.
- **Cómo se cuenta.** El tiempo hasta el primer token queda fuera de esas cifras: de 0,2 a 0,4 s en todos, salvo 0,9 s en Basalt con JSON. Contándolo, como hace Basalt en su propio registro, su JSON sale a unos 123 tokens por segundo, no a 157.
- **Ajustes distintos.** Basalt deja libres 700 MiB de la tarjeta y los otros 512 MiB; PolyStrata guarda el contexto en otro formato (`q8_0`; los demás, `int8`).
- **Dispersión.** PolyStrata con JSON dio 64, 51 y 52 en sus tres corridas.
- **No son las cifras de `basalt-bench`** de [más arriba](#resultados) (60, 159 y 68). Las preguntas son las mismas, pero `basalt-bench` responde a la conversación y a la prosa con temperatura 0,6 y 1200 tokens, usa otro contexto y cuenta de otra forma.
- **Las respuestas no se repiten.** Las tres respuestas a la pregunta de JSON salieron iguales en los cuatro casos; las de conversación y prosa, distintas en los cuatro, aun con temperatura 0 ([por qué](#la-misma-pregunta-da-textos-distintos)). Cada velocidad es, pues, de tres textos que no son idénticos.
- Los tres motores se compilaron antes del cambio de [coma flotante](CUDA-COMPILADOR.md#coma-flotante) de la herramienta.

## Coma flotante: lo que enseñó Basalt

Tres de las nueve pruebas de núcleos (`dec_gdn_parity`, `gqa_attn_parity` y `gdn_seg_split_parity`) no daban el resultado exacto. Comparan **bit a bit**: un núcleo nuevo contra el núcleo al que sustituye, o contra unas huellas guardadas. Las diferencias eran de redondeo (como mucho 1,3 × 10⁻⁷ del valor mayor en `gdn_seg_split`), pero para esas pruebas un bit distinto es un fallo.

Para buscar la causa se comparó, en Linux y núcleo a núcleo, el código de tarjeta que escribe el compilador de NVIDIA con el que escribe clang. Salieron tres diferencias, que valen para cualquier motor y están contadas en la [guía](CUDA-COMPILADOR.md#coma-flotante). Dos se arreglaron en la herramienta. La tercera es la que toca a estas pruebas: **cuándo se juntan una multiplicación y una suma en una sola operación (FMA)**, que redondea una vez en lugar de dos.

| Lo que está escrito | `nvcc` | clang, por defecto | clang con `-ffp-contract=on` | La herramienta desde el 24-dic |
| --- | --- | --- | --- | --- |
| `a * b + c` en una expresión | Junta | Junta | Junta | Junta |
| `p = a * b;` y, en otra sentencia, `p + c` | Junta | Junta | **No junta** | Junta |
| Una resta: `a * b - c`, `c - a * b` | Junta (lo hace su ensamblador) | Junta | Junta | Junta (lo hace el ensamblador) |
| Un producto que además se guarda o se usa en otra cuenta | **No junta** | Junta | No junta | No junta |
| Con `--fmad=false` | No junta nada | Lo mismo (la herramienta lo traduce) | | Lo mismo |

(La tabla es el código máquina final, leído el 24-dic con el desensamblador de NVIDIA en lo que compilan `nvcc` 12.9.86 y clang. La primera versión, del 23-dic, miraba solo lo que escribe el compilador de NVIDIA y decía que `nvcc` no junta las restas. Su compilador no las junta, pero las deja sin fijar el redondeo y su ensamblador las junta después.)

Consecuencia: **hasta el 23-dic ningún modo de clang juntaba en los mismos sitios que `nvcc`.** Desde el 24-dic la herramienta le pide a clang la regla que sigue el compilador de NVIDIA y, sin opción ninguna, escribe lo mismo que `nvcc` en los núcleos de prueba ([guía](CUDA-COMPILADOR.md#las-fusiones-medidas)).

Con Basalt la comparación se hizo con el `nvcc` de verdad, sin tarjeta, sobre sus archivos de GDN y de atención (161 núcleos, para sm_120): escriben exactamente las mismas operaciones que con `nvcc` 53 núcleos (antes 15), se acercan 114 y no se aleja ninguno. Los que no llegan a iguales es por la forma del código, no por la regla: `nvcc` despliega más los bucles, y cada compilador deja distinto número de operaciones. De los 35 núcleos de atención solo 2 salen iguales, antes y ahora. **Falta repetir las tres pruebas en la tarjeta con Basalt recompilado así.**

Lo que se vio en la tarjeta. Las dos primeras columnas son del 23-dic (21:06 a 21:20), con la herramienta de ese día: sin opción y con `-Xarch_device -ffp-contract=on` en `CMAKE_CUDA_FLAGS`. La tercera es del 24-dic, con la herramienta que junta donde `nvcc` (`c9586f01` o posterior) y sin ninguna opción:

| Prueba | 23-dic, por defecto | 23-dic, con `on` | 24-dic, sin opción |
| --- | --- | --- | --- |
| `gdn_seg_split_parity` | Falla en 30 casos | **Pasa** (0) | **Pasa** (0) |
| `dec_gdn_parity` | 145 líneas de diferencias | 120: desaparecen las de la salida cuantizada; quedan las que comparan la misma columna con dos anchos de ventana | **Pasa** (0) |
| `gqa_attn_parity` | Coincide 1 de 4 huellas | Igual | Sigue fallando, y en lo que se miró de su salida solo por las huellas |
| Velocidad (conversación, JSON, prosa) | 82,0, 153,1 y 82,8 | 84,6, 156,4 y 81,3: sin cambio que se pueda demostrar | Sin medir |

El 24-dic solo se lanzaron las tres pruebas de núcleos. Basalt entero compilado con esa herramienta, y su velocidad, están sin medir.

Sobre lo que queda:

- **`gqa_attn_parity` no pasa con clang, y difícilmente pasará.** Sus huellas son los bits que da el `nvcc` del autor, con sus fusiones. Con la herramienta del 24-dic clang junta con la misma regla, pero en los núcleos de atención su código tiene otra forma que el de `nvcc` (2 iguales de 35). Probado el 24-dic en la tarjeta: sigue fallando, y en las líneas de su salida que se miraron solo por las huellas (no fue una revisión completa). No dice que el núcleo calcule mal: es una prueba de que el código no ha cambiado, no de que sea correcto.
- **`dec_gdn_parity` pasa con la herramienta del 24-dic**, sin ninguna opción: ninguna diferencia (24-dic, en la tarjeta). Lo que quedaba con `on` comparaba dos versiones del mismo núcleo que escriben la fórmula de forma distinta, y `on` solo iguala lo que está escrito igual. La otra vía, `-Xarch_device -ffp-contract=off` (lo que hace `--fmad=false` en `nvcc`: no juntar nada que no esté escrito con `fmaf`), sigue **sin probar**: Basalt compila con ella, pero no se ha ejecutado.

Si un motor necesita el mismo resultado bit a bit, la opción segura es `--fmad=false`: es de `nvcc`, la herramienta la entiende, y con ella los dos compiladores escriben las mismas operaciones.

## La misma pregunta da textos distintos

Con temperatura 0 el motor elige siempre el token más probable, así que tres peticiones iguales deberían dar el mismo texto. No lo dan. Esto sale de los textos guardados de la comparación: tres respuestas por pregunta, al mismo servidor ya cargado.

| Motor | JSON | Conversación | Prosa |
| --- | --- | --- | --- |
| Basalt | Las tres iguales | Distintas | Distintas |
| Basalt compilado con `-ffp-contract=on` | Las tres iguales | Distintas | Distintas |
| Strata, con modelo de borrador y sin él | Las tres iguales | Distintas | Distintas |
| PolyStrata | Las tres iguales | Distintas | Distintas |

Las respuestas se separan pronto: en conversación, entre el carácter 1 y el 314 según el motor y la corrida; en prosa, entre el 16 y el 54. Todas tienen sentido.

Así que no es cosa del puerto a macOS, ni de las fusiones de la sección anterior, ni del borrador: les pasa a los tres motores (PolyStrata y Basalt vienen del código de Strata), y a Strata también sin modelo de borrador.

La explicación está en la documentación del propio Basalt ([colocación](https://github.com/TheFormidable/basalt/blob/macos-intel/docs/configuration/placement.md), [calidad](https://github.com/TheFormidable/basalt/blob/macos-intel/docs/precision/quality.md#greedy-identity), [plataformas](https://github.com/TheFormidable/basalt/blob/macos-intel/docs/platforms.md)):

- En un modelo de expertos que no cabe en la tarjeta, un experto que la tarjeta no tiene lo puede calcular el procesador, y la tarjeta y el procesador redondean distinto.
- El motor cambia de sitio los expertos según los que se van usando. Por eso la misma pregunta, más tarde en la misma sesión, puede dar otro texto: las peticiones anteriores movieron expertos.
- Para comparar textos, su autor fija antes la colocación (`--adapt-swaps 0 --peer-adapt-swaps 0` y un `--expert-cache N` fijo) o arranca el motor de cero cada vez.
- Y avisa de que una tarjeta que además dibuja el escritorio, como aquí, tiene una memoria libre que cambia de un arranque a otro, y con ella lo que cabe.

**Sin comprobar en el Mac:** que con la colocación fijada las tres respuestas salgan iguales. Hasta entonces es la explicación más probable, no una demostrada. Los registros guardados de la comparación no lo aclaran (leídos el 24-dic): el servidor de Basalt no apunta ningún movimiento de expertos mientras atiende; solo avisa, al arrancar, de que el conjunto entero no cabe en la RAM. Que el JSON salga igual encaja con ella (es un texto casi obligado, donde un redondeo difícilmente cambia el token elegido), pero eso es una suposición.

Para quien mida: una diferencia entre dos textos no dice nada de un cambio en el motor o en el compilador si antes no se ha fijado la colocación.

## Memoria

- Basalt fija en la RAM unos 15 GiB de este modelo: lo que no cabe en la tarjeta se queda ahí, y de ahí va a la tarjeta la parte que cada token necesita.
- Al cargar avisó de que lo que necesita (19,8 GiB) no cabía entre la tarjeta y la RAM libres (19,6 GiB), y dejó 26 piezas del modelo (sus «expertos») para leerlas del disco.
- En el peor momento quedaron 4,5 GiB de RAM libres, de 32. Con menos de unos 19 GiB libres al empezar, el guion de prueba no lo lanza.
- En la tarjeta usó entre 4,2 y 5,2 GiB, dejando libres los 700 MiB que se le piden.

## Lo que cambió en xnu-nvg por este caso

| Cambio | Commit | Validado en la RTX 5050 |
| --- | --- | --- |
| Fijar mucha RAM ya no bloquea el escritorio (mapeo DMA) | `8e806771` | Sí: cargas de 15 GiB sin ningún informe de WindowServer |
| `xnvg-cuda` compila para sm_120 y sm_120a, con clang 20.1.7 o 23.1.7 | `526102af` | Sí, con el 23.1.7 (llama.cpp y Basalt). Con el 20.1.7, no |
| Un núcleo con `__cluster_dims__` ya no compila en silencio | `36daf970` | En parte: el arreglo se vio funcionar en dos núcleos de Basalt, antes de existir el aviso |
| `-use_fast_math` se traduce como lo que hace NVIDIA, la raíz cuadrada exacta por defecto y `--fmad=false` | `3d7ddc9f`, `996d7bfa` | Sí, con una sonda propia: antes y después del arreglo, con dos compiladores ([guía](CUDA-COMPILADOR.md#coma-flotante)). Ni llama.cpp ni Basalt se han ejecutado todavía recompilados con ello |
| Con `-use_fast_math`, las once funciones rápidas de NVIDIA y no solo cinco (24-dic) | `3eaf112f` | Sí, con la sonda propia (24-dic, clang 19.1.7 y 23.1.7): las seis nuevas no se apartan de la función más de 7,8e-6 ([guía](CUDA-COMPILADOR.md#coma-flotante)). Basalt no se ha ejecutado recompilado con ello |
| Multiplicar y sumar se juntan donde las junta `nvcc` (24-dic) | `c9586f01` | Sí, con la sonda propia (24-dic, clang 19.1.7 y 23.1.7): la suma y la resta salen juntas y el producto que además se guarda, no. Comparado también con el `nvcc` de verdad núcleo a núcleo, sin tarjeta ([guía](CUDA-COMPILADOR.md#las-fusiones-medidas)). Las tres pruebas de núcleos de Basalt compiladas así se lanzaron en la tarjeta el 24-dic: dos pasan sin ninguna diferencia ([arriba](#coma-flotante-lo-que-enseñó-basalt)). Basalt entero no se ha ejecutado recompilado con ello |

## Lo que queda abierto

- **Repetir las respuestas con la colocación fijada** (`--adapt-swaps 0 --peer-adapt-swaps 0 --expert-cache N`), para confirmar [por qué la misma pregunta da textos distintos](#la-misma-pregunta-da-textos-distintos). Tampoco se ha mirado si en Linux, con el mismo equipo, pasa lo mismo.
- **Basalt entero compilado con la herramienta del 24-dic** (junta multiplicaciones y sumas donde `nvcc`, y con `-use_fast_math` usa las funciones rápidas de NVIDIA en `expf`, `powf`, `tanhf` y otras tres: [guía](CUDA-COMPILADOR.md#coma-flotante)): la versión `354283a`, compilada así, generó en la tarjeta el 25-dic ([arriba](#puesto-al-día-el-24-dic-la-versión-354283a)), en una sola corrida y sin repetir la comparación con los otros motores. La primera versión, la de este documento, no se ha vuelto a ejecutar compilada así. Tampoco se ha ejecutado ninguna compilada con `--fmad=false`.
- **Sin validar físicamente:** la rama `macos-intel` tal como está publicada (la `macos-intel-354283a` sí corrió tal cual), `gemma4` (solo compila), y cualquier tarjeta que no sea la RTX 5050.
- **Sin probar:** el servidor con la API de OpenAI desde otros programas, los demás modelos (los de `mistral5`, `inkling2` y `deepseek41` tienen núcleos con grupos sin arreglar) y la comparación con el mismo equipo arrancado en Linux.
- **La calidad de las respuestas** no se ha medido: solo se ha leído que tienen sentido.
- **Proponer el puerto al autor de Basalt**: sin hacer.

## Lo que este caso enseña para portar otro motor

1. **Mira primero qué tarjeta y qué compilador pide.** Si usa cosas de sm_120 (grupos de bloques, FP4, TMA), hace falta clang 23.1.7.
2. **Compila primero en Linux con el mismo clang.** Los errores de clang frente a `nvcc` salen igual, y no gastas tiempo del Mac.
3. **La capa de sistema se prueba sin tarjeta.** Si el motor la tiene separada, compílala sola con el clang de Apple y pásale sus pruebas.
4. **Empieza por las pruebas pequeñas del propio motor**, una a una y con `xnvg-cuda gpu`. El Xid 13 salió en una prueba de un segundo, no con el modelo cargado.
5. **Lo que clang acepta sin hacer nada es lo más peligroso.** `__cluster_dims__` compilaba, enlazaba y arrancaba.
6. **Si el motor fija mucha RAM, vigila el escritorio y la RAM libre**, no solo la tarjeta.
7. **Mide con el modo que el autor usa para medir.** Aquí, el servidor; la orden de un solo uso iba cuatro veces más lenta por diseño.
8. **Si las pruebas comparan bit a bit, decide antes cómo se juntan multiplicaciones y sumas.** `--fmad=false` da lo mismo en los dos compiladores. Sin ella, la herramienta junta con la regla de `nvcc`, pero los bits solo coinciden donde los dos compiladores dejan el código con la misma forma. En Basalt eso bastó para dos de sus tres pruebas.
9. **Antes de comparar textos entre corridas, mira qué dice el autor sobre repetirlas.** En un motor que reparte el modelo entre la tarjeta y el procesador, la misma pregunta puede dar otro texto sin que nada esté roto.
