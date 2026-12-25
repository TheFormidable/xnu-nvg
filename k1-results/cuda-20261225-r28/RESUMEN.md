# CUDA en reinicio28 (25-dic-2026, 620.85.02)

Tres corridas en la RTX 5050, una detrás de otra, con el cerrojo de la GPU, sin Isaac delante y por orden suya de las 09:08 UTC de probarlo todo. El NVGRM cargado es el mismo binario que en reinicio26 y reinicio27, así que su visto bueno seguía vigente. Ninguna añadió líneas de Xid ni de `assert` al registro del kernel, y no hubo `hash_mismatch` ni pánico. El runtime, el probe y el guion (`native/`, `tools/cuinit`, `tools/tanda/70-cuda.sh`) no cambian entre el commit de la copia que las corrió (`74bfd6e0`) y el del paquete (`1244e43f`).

## 1. La tanda entera

`tools/tanda/70-cuda.sh DIR api,dylib,vk,optix,managed`, una corrida, 152 s (09:50 UTC).

- 45 PASS, 2 FAIL, 0 SKIP ([checks.txt](checks.txt), tal como salieron). Es la primera con todo a la vez: las librerías del toolkit, CUPTI 13, la fase de Vulkan repetida y OptiX.
- `vk-again` PASS: 49 conexiones con el driver del kernel tras la primera vez y 49 tras la segunda. Con eso «recursos» da por explicadas las 3 de la fase de Vulkan.
- Registro del kernel: 6 líneas de `assert` antes y 6 después, todas de las 08:19 a las 08:22 UTC (`vaHi <= pMemBlock->end @ gpu_vaspace.c:1801`), anteriores a estas pruebas. Contador de Xid del RM: 0 antes y después.

Los dos FAIL son de OptiX:

**El denoiser no se creó porque a la copia le faltaba `nvoptix.bin`.**

```
RT_PROBE OPTIX_TRACE PASS pixels 1024/1024 (hits 209, misses 815) launch 0.060 ms, first 0x1 centre 0x100
OPTIX_LOG 2 DENOISER: Unable to load denoiser weights: Could not open optix denoiser weights file /usr/share/nvidia/nvoptix.bin
RT_PROBE OPTIX_DENOISE REFUSED optixDenoiserCreate = 7990 (OPTIX_ERROR_INTERNAL_ERROR)
```

El runtime sirve `/usr/share/nvidia/NOMBRE` desde el directorio de las librerías del driver. En el de la copia no estaba el archivo (la traza del cargador: `openat` y `fopen` de esa ruta con error 2). En el paquete instalado sí está: 66 076 228 bytes, sha256 `fe7293e08ee56888203012c0a632ad348d9948622524dd6ee137ad2d846c53b8`. `prepare_driver.py` no lo sacaba del instalador de NVIDIA; desde `fd94d9f2` sí, y con ese mismo sha256.

**«recursos»: 4 conexiones quedan tras OptiX, sin explicar.**

```
RES after_cuda_vk_2 fds=29 sockets=5 rm_live=49 threads=4 rss_mb=506.4
RT_PROBE OPTIX_PRIMARY_CTX before_retain active=0
RES after_optix_trace_ctx_destroy fds=46 sockets=16 rm_live=83 threads=7 rss_mb=743.1
RES after_optix_denoise_ctx_create fds=51 sockets=16 rm_live=84 threads=7 rss_mb=790.9
RES after_optix_denoise fds=51 sockets=16 rm_live=84 threads=7 rss_mb=790.9
RES after_optix_ctx_destroy fds=46 sockets=16 rm_live=83 threads=7 rss_mb=775.0
RT_PROBE OPTIX_PRIMARY_CTX after_release active=0
RES after_optix fds=31 sockets=7 rm_live=53 threads=4 rss_mb=713.5
RES done fds=25 sockets=7 rm_live=53 threads=3 rss_mb=713.5
```

Un contexto primario de CUDA son 30 conexiones (75 con él y 45 sin él, en la fase de la API de esta misma corrida). Con el contexto vivo, tras destruir el contexto de OptiX del trazado, hay 83 = 49 + 30 + 4. Como el denoiser no llegó a crearse, la librería no retuvo el contexto de CUDA (`active=0` tras soltarlo), y al soltarlo quedaron 53 = 49 + 4, con 2 *sockets* más que antes de la fase. El 21-dic el denoiser sí se creó, el contexto quedó retenido y las 83 del final se dieron por explicadas con él: estas 4 iban dentro.

Lo que dice el registro de esta corrida, tramo a tramo de la fase (aperturas del dispositivo, mapeos de CPU, peticiones de memoria al RM y liberaciones):

| Hasta la marca | Aperturas | Mapeos | Pide | Libera | Conexiones |
|---|---|---|---|---|---|
| `after_optix_trace_ctx_destroy` | 35 | 24 | 48 | 9 | 83 |
| `after_optix_denoise_ctx_create` | 1 | 1 | 9 | 0 | 84 |
| `after_optix_ctx_destroy` | 0 | 0 | 0 | 9 | 83 |
| `after_optix` | 0 | 0 | 0 | 43 | 53 |

Ninguna petición de memoria hecha durante la fase quedó sin liberar. El segundo contexto de OptiX (el del denoiser) no dejó ninguna conexión: 83 antes de crearlo y 83 después de destruirlo. No se sabe qué son las 4 ni si cada uso de OptiX deja otras 4: el trazado solo se hace una vez por proceso.

## 2. La fase de OptiX sola, con `nvoptix.bin` en su sitio

`tools/cuinit/cuinit.sh TAG o cudaboost,cubin`, una corrida (10:41 UTC), con el archivo copiado al directorio del driver de la copia (mismo sha256 que el del paquete). Resultado 0, 6 líneas de `assert` antes y 6 después (las mismas), WindowServer sin cambios.

```
RT_PROBE OPTIX_PRIMARY_CTX before_retain active=0
optix function table abi 87 in 413.0 ms
RT_PROBE OPTIX_TRACE PASS pixels 1024/1024 (hits 209, misses 815) launch 0.067 ms, first 0x1 centre 0x100
RES after_optix_trace_ctx_destroy fds=46 sockets=16 rm_live=79 threads=6 rss_mb=590.8
RES after_optix_denoise_ctx_create fds=51 sockets=16 rm_live=80 threads=6 rss_mb=635.9
RT_PROBE OPTIX_DENOISE PASS mean 0.4988 variance 0.013300 -> 0.000065 (state 11721056, scratch 11721056 bytes) in 22.3 ms
RES after_optix_denoise fds=51 sockets=16 rm_live=80 threads=6 rss_mb=671.1
RES after_optix_ctx_destroy fds=46 sockets=16 rm_live=79 threads=6 rss_mb=655.1
RT_PROBE OPTIX_PRIMARY_CTX after_release active=1
RES after_optix fds=46 sockets=16 rm_live=79 threads=6 rss_mb=654.1
RES done fds=40 sockets=16 rm_live=79 threads=6 rss_mb=654.1
RT_PROBE DONE rc=0
```

El trazado y el denoiser pasan, con las mismas cifras de imagen que el 21-dic. Con el denoiser creado la librería retiene el contexto de CUDA (`active=1` tras soltarlo) y quedan 79: descontadas las 30 del contexto y las 45 que deja `cuInit` en las demás corridas, las mismas 4. La tanda entera no se repitió: `tools/cuinit/cuinit.sh` admite una corrida de su fase `c` por arranque.

## 3. Lo validado de la guía de motores

`tarjeta9.sh` con las partes «validado», «cupti» y «compara», sin descargas (09:53 a 10:40 UTC). Clon de la guía en `5a68181e`, llama.cpp `b4db4ebf`, Qwen3.5-9B Q4_K_M.

- El ejemplo de la guía: PASS. `test-backend-ops` de llama.cpp: 24 832 de 24 832 (1188 s).
- CUPTI 13.0.85: la sonda repetida pasa (2 registros de copias de memoria) y el ejemplo pasa sobre el cargador de la copia.
- llama.cpp compilado con la herramienta del 24-dic (B) frente al de antes (A), 30 capas pedidas y 30 de 33 en la tarjeta, 3 corridas de cada uno: A 35,40, 35,44 y 35,42 t/s; B 35,45, 35,56 y 35,53 t/s (medianas 35,42 y 35,53, +0,3 %). B pasa `test-backend-ops` (24 832 de 24 832). Cada uno repite su texto y los dos textos son distintos, como en reinicio26.
- Antes de una corrida de A y de una de B la tarjeta tenía 978 MiB libres en vez de unos 6100; no se identificó qué la ocupaba en ese instante, y esas dos corridas dieron la misma velocidad y las mismas capas que las demás.
- Registro del sistema tras cada paso: 0 Xid, 0 `hash_mismatch`.

Los registros en crudo no se han subido. Explicado en [docs/CUDA-UVM.md](../../docs/CUDA-UVM.md#la-tanda-de-cuda) y en [docs/OTROS-MOTORES.md](../../docs/OTROS-MOTORES.md#qué-está-validado-en-la-tarjeta).
