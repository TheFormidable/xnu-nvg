# CUDA y llama.cpp en macOS 26.7.5 (28-dic-2026, 620.85.02)

Primera vez de CUDA en macOS 26. RTX 5050, paquete `cand2` (compilado desde `a25e76f6`), con el cerrojo de la GPU. Isaac dio su visto bueno para este arranque a las 20:48 UTC y lanzó él la primera corrida. La copia que corrió las pruebas es ese mismo commit, de modo que el runtime probado es el del paquete.

**Resultado: igual que en Sequoia.** La tanda pasa entera, y Qwen3.5-9B con las 33 capas en la tarjeta va a 53,2 t/s (53,7 en Sequoia) y escribe el mismo texto.

## 1. La tanda de CUDA

`tools/tanda/70-cuda.sh DIR api,dylib,vk,optix,managed`, una corrida, 135 s (22:37 a 22:40 UTC).

- 47 PASS, 0 FAIL, 0 SKIP, 1 INFO ([checks.txt](checks.txt), tal como salieron). Son las mismas comprobaciones que en [reinicio32](../cuda-20261225-r32/RESUMEN.md) menos la parte `img` (lo que usa de CUDA la capa de Smooth Motion), que no se pidió: en macOS 26 está sin pasar.
- El INFO es «recursos», con todo explicado: 83 conexiones con el driver del kernel al final, las mismas que en reinicio32.
- Ninguna línea nueva de Xid ni de `assert` en el registro del kernel. Contador de Xid del RM: 0 antes y después.

**Una diferencia:** la comprobación corta de memoria gestionada (`mem-managed`) da bien sus 1024 palabras, pero tardó 442,4 ms. En las cuatro tandas de Sequoia que están en el repositorio tardó 2,7, 14,9, 20,3 y 23,3 ms. La causa, en el [apartado 3](#3-memoria-gestionada-la-primera-escritura-en-cada-bloque). Desde el 29-dic la tanda da FAIL a una línea así.

## 2. llama.cpp con las 33 capas en la tarjeta

llama.cpp `b4db4ebf` sin modificar, Qwen3.5-9B Q4_K_M, la misma pregunta y las mismas opciones que en Sequoia: `-ngl 99 -fit off -ub 256 -c 2048`, temperatura 0. Cinco corridas seguidas a las 23:25 UTC, 2 minutos en total.

| Corrida | macOS 26.7.5 | Sequoia (21-dic) |
|---|---|---|
| Con el impulso de relojes de CUDA | 53,57 y 52,90 t/s | 53,68 y 53,58 |
| Sin él (`CUDA_DISABLE_PERF_BOOST=1`, como lo deja el driver) | 53,37 y 52,94 | sin medir |
| Con memoria unificada (`GGML_CUDA_ENABLE_UNIFIED_MEMORY=1`) | 53,46 | 53,02 (con `-ub 512`) |

- Los cinco textos son idénticos entre sí y al de Sequoia.
- Memoria de vídeo: 5533 MiB libres antes y 5534 después. El proceso llenó 5349 MiB, y 5105 con la memoria unificada. Hacen falta unos 5450 MiB libres para que quepa sin ella.
- Temperatura: 49 °C al empezar, 65 °C como máximo y 48 °C al acabar; potencia máxima, unos 133 W. La tarjeta volvió al reposo (P8, 12,3 W) y no quedó ningún proceso vivo.
- Ningún Xid ni `assert` nuevo. El contador de Xid del RM estaba en 3 antes y después: los tres son de una prueba de Metal 4 ajena a esta, hecha entre las dos corridas.

**Con parte del modelo en la CPU va más lento, como en Sequoia.** En la primera corrida (22:40 UTC) el guion de prueba eligió 29 de las 33 capas, porque pedía más memoria libre de la necesaria: 31,43 t/s con el impulso de relojes y 30,67 y 26,25 sin él. Con las librerías que usan las apps de escritorio de los motores, compiladas con el candidato anterior (`cand1`), 29,06. El mismo texto en todas.

## 3. Memoria gestionada: la primera escritura en cada bloque

Medido entre las 23:46 y las 23:53 UTC, en el mismo arranque, unos segundos de tarjeta en total. Todas las palabras, bien; ningún Xid nuevo.

- **Lo lento es solo la primera escritura del procesador en cada bloque nuevo de 2 MiB.** En 175 vueltas de reservar, escribir, lanzar un kernel, leer y liberar, esa escritura tardó de mediana entre 374 y 386 ms según la corrida (423 como máximo), y ningún otro paso pasó de 3,1 ms. En 8 MiB escritos página a página hubo cuatro escrituras lentas (464, 462, 442 y 489 ms), justo la primera de cada bloque; las otras 2044 no pasaron de 2,6 ms.
- **La causa: macOS busca 2 MiB seguidos por toda la memoria y no los encuentra.** Para cada bloque, `nvidia-uvm` pide 2 MiB contiguos marcados como «si no es barato, no» (`__GFP_NORETRY`), y si no los hay usa trozos de 64 KiB. Nuestra capa no hacía caso de esa marca. macOS recorre entonces las páginas de todo el Mac tres veces (`vm_page_find_contiguous`), y en este arranque no encontró ningún hueco así, ni a las 2 horas de encendido ni a las 3 y media.
- **Lo confirma el registro del kernel de macOS**, que anota cada vuelta fracasada: en todo el arranque hay 198 búsquedas fallidas, todas de 512 páginas (2 MiB), con 8,1 millones de páginas miradas por vuelta, y todas en estas pruebas. Un programa que pide 2 MiB seguidos sin usar la tarjeta tarda lo mismo: 18 rechazos de 18, entre 389 y 530 ms.
- **No afecta a la memoria fijada** (`cuMemHostAlloc`: 2 MiB en 1 a 2,7 ms, 16 MiB en 4) ni al resto del driver.
- **Arreglo:** `df2e75b2`. Una petición así de más de 64 KiB se contesta que no al momento, y `nvidia-uvm` sigue por el mismo camino que ya recorría en estas pruebas. Validado en la tarjeta el 31-dic con `cand13`: 0,5 ms ([resultado](../cuda-20261231-cand13/RESUMEN.md)).

## Qué no cubre

`test-backend-ops`, los otros cuatro motores, las apps de escritorio, otros modelos y la parte `img` de la tanda: sin pasar en macOS 26.

Los registros en crudo no se han subido. Explicado en [docs/CUDA-UVM.md](../../docs/CUDA-UVM.md#la-tanda-de-cuda) y en [docs/OTROS-MOTORES.md](../../docs/OTROS-MOTORES.md#macos-26).
