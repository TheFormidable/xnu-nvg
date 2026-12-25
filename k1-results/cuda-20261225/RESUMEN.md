# Tanda de CUDA en reinicio26 (25-dic-2026, 620.85.02)

`tools/tanda/70-cuda.sh DIR api,dylib,vk,optix,managed`, una corrida, 330 s, con el cerrojo de la GPU y el visto bueno de Isaac para el NVGRM de este arranque. Clon en el commit 5a68181e. RTX 5050.

- 42 PASS, 3 FAIL, 1 SKIP ([checks.txt](checks.txt), tal como salieron).
- Registro del sistema desde el inicio de la corrida: 0 Xid, 0 `hash_mismatch`. El contador de Xid del RM estaba en 1 antes y después.
- Los tres FAIL: cuDNN había pasado (su `CUDA_LIBS cudnn PASS` está en el registro, en mitad de una línea de traza, y el guion no lo leyó); el del denoiser es OptiX sin ejecutar (probe compilado sin las cabeceras del SDK de OptiX); «recursos» son 3 conexiones al RM que quedan tras la fase de Vulkan, las mismas que en las corridas desde el 18-dic.
- Con el guion arreglado (4f097504) las mismas líneas dan 42 PASS, 1 FAIL (recursos) y 1 SKIP (OptiX): `tools/tanda/testdata/70-cuda/25dic.checks.txt`.
- Los registros en crudo no se han subido.

Explicado en [docs/CUDA-UVM.md](../../docs/CUDA-UVM.md#la-tanda-de-cuda).

## La fase de Vulkan con CUDA, dos veces en un proceso (mismo arranque, commit 74bfd6e0)

Para saber si las 3 conexiones son estado que la librería guarda una vez o una fuga por uso. `tools/cuinit/cuinit.sh TAG v cudaboost,cubin`, una corrida, con el cerrojo de la GPU; probe y runtime compilados del commit 74bfd6e0. Resultado 0, líneas de Xid o de `assert` del kernel 4 antes y 4 después, WindowServer sin cambios.

```
RES vk_device_created fds=18 sockets=0 rm_live=81 threads=6 rss_mb=240.3
RES before_vk_interop fds=47 sockets=14 rm_live=119 threads=11 rss_mb=427.3
RT_PROBE CUDA_VK memory PASS CUDA->Vulkan 1024/1024, Vulkan->CUDA 1024/1024, device pointer 0x32f000000
RES after_vk_memory fds=47 sockets=14 rm_live=121 threads=11 rss_mb=427.9
RT_PROBE CUDA_VK semaphore PASS CUDA signal -> Vulkan wait, Vulkan signal -> CUDA wait
RES after_vk_semaphore fds=47 sockets=14 rm_live=121 threads=11 rss_mb=427.9
RES after_vk_interop fds=47 sockets=14 rm_live=121 threads=11 rss_mb=427.9
RES after_vk_buffers_freed fds=47 sockets=14 rm_live=120 threads=11 rss_mb=427.9
RES after_vk_ctx_release fds=32 sockets=5 rm_live=90 threads=8 rss_mb=370.5
RES after_cuda_vk fds=29 sockets=5 rm_live=48 threads=4 rss_mb=364.9
RES vk_device_created_2 fds=32 sockets=5 rm_live=90 threads=8 rss_mb=370.7
RES before_vk_interop_2 fds=47 sockets=14 rm_live=120 threads=11 rss_mb=434.0
RT_PROBE CUDA_VK2 memory PASS CUDA->Vulkan 1024/1024, Vulkan->CUDA 1024/1024, device pointer 0x32f000000
RES after_vk_memory_2 fds=47 sockets=14 rm_live=121 threads=11 rss_mb=434.0
RT_PROBE CUDA_VK2 semaphore PASS CUDA signal -> Vulkan wait, Vulkan signal -> CUDA wait
RES after_vk_semaphore_2 fds=47 sockets=14 rm_live=121 threads=11 rss_mb=434.0
RES after_vk_interop_2 fds=47 sockets=14 rm_live=121 threads=11 rss_mb=434.0
RES after_vk_buffers_freed_2 fds=47 sockets=14 rm_live=120 threads=11 rss_mb=434.0
RES after_vk_ctx_release_2 fds=32 sockets=5 rm_live=90 threads=8 rss_mb=376.7
RES after_cuda_vk_2 fds=29 sockets=5 rm_live=48 threads=4 rss_mb=371.0
RT_PROBE CUDA_VK again PASS rm_live 48 -> 48, fds 29 -> 29, threads 4 -> 4
rm_descriptors opened=215 closed=167 open_failed=0 close_failed=0
RES done fds=23 sockets=5 rm_live=48 threads=3 rss_mb=371.0
```

Aquí la fase corre sola, sin las de antes: por eso acaba en 48 y no en 49 (falta la conexión del asignador por *stream*, que es de la fase de la API).

Memoria que la librería pide al RM y memoria que libera, contadas en las notas `NVG_HEAP_EXTRA_NATIVE` y `NVG_HEAP_FREE_NATIVE` del runtime (ninguna nota de rechazo):

| Tramo | Primera vez | Segunda vez |
|---|---|---|
| instancia (solo la primera vez) y dispositivo de Vulkan | pide 159, mapea 55 | pide 95, mapea 32 |
| `cuInit` (solo la primera vez) y contexto de CUDA | pide 38, mapea 26 | pide 38, mapea 23 |
| memoria compartida | pide 6, mapea 2 | pide 4, mapea 1 |
| semáforo compartido | pide 2, mapea 1, libera 3 | pide 2, mapea 1, libera 3 |
| destruir lo importado y los búferes | libera 5 | libera 5 |
| soltar el contexto de CUDA | libera 42 | libera 42 |
| destruir el dispositivo de Vulkan | libera 95 | libera 95 |

Al acabar quedan sin liberar 66 peticiones, todas de la primera vez: la memoria de la instancia (28 bloques, cada uno con su rango virtual), cuatro bloques del primer dispositivo (`0x30` de 512 KiB, `0x33` de 2 MiB, `0x41` de 512 KiB y `0x5b` de 512 KiB, con sus rangos) y uno del primer envío (`0x61`, 512 KiB, con su rango). Son los mismos cinco de la tanda; `0x33`, `0x5b` y `0x61` son los que la librería mapea en la CPU, y de ahí las 3 conexiones. La segunda vez no deja ninguno: sus 139 peticiones (95 de ellas al crear el dispositivo) quedan liberadas, y al destruir el dispositivo se liberan 95.

La memoria residente del proceso en la misma marca: 364,9 MB la primera vez y 371,0 MB la segunda. Con dos muestras no se sabe si crece por uso.

## La misma fase, repetida en reinicio27 (25-dic, 06:19 UTC)

Una corrida, con el cerrojo de la GPU y el visto bueno de Isaac para ese arranque; la misma copia del clon (74bfd6e0). Resultado 0, líneas de Xid o de `assert` del kernel 0 antes y 0 después, WindowServer sin cambios.

Las 20 marcas `RES` dan los mismos descriptores, sockets, conexiones e hilos que las de arriba, una por una, y el veredicto es el mismo: `RT_PROBE CUDA_VK again PASS rm_live 48 -> 48, fds 29 -> 29, threads 4 -> 4`. La cuenta de memoria pedida y liberada al RM es idéntica, número a número, y quedan sin liberar los mismos bloques de la primera vez.

Lo que cambia es la memoria residente del proceso: 360,9 MB tras la primera vez y 379,5 MB tras la segunda (en reinicio26, 364,9 y 371,0). En las dos corridas soltar el contexto de CUDA devuelve 57,3 MB; crearlo la segunda vez sube 63,3 MB en una y 75,4 MB en la otra. No son conexiones ni memoria pedida al RM. Con dos veces por corrida no se sabe si sigue subiendo con más usos.
