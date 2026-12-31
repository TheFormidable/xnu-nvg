# CUDA, llama.cpp y Ollama en cand13, macOS 26.7.5 (31-dic-2026, 620.85.02)

RTX 5050, paquete `cand13` (compilado desde `9b790575`), arrancado sano a las 18:27 UTC. Isaac pidió las pruebas a las 18:16 y a las 18:29 UTC, y a las 18:30 apuntó él su visto bueno a CUDA para este arranque. La copia que las corrió es ese mismo commit, de modo que el runtime probado es el del paquete. Con el cerrojo de la GPU y con una parada automática a 70 °C.

**Resultado: la tanda pasa entera, por primera vez en macOS 26 con la parte `img`, y la memoria gestionada ya se estrena al momento: 0,5 ms, donde antes eran 442. llama.cpp pasa su prueba completa de operaciones (24 832 de 24 832) y va igual de rápido que en Sequoia, y Ollama genera con el modelo entero en la tarjeta.**

## 1. La tanda de CUDA

`tools/tanda/70-cuda.sh DIR api,dylib,vk,optix,managed,img`, una corrida, 96 s (18:47 a 18:49 UTC).

- 68 PASS, 0 FAIL, 1 SKIP, 1 INFO ([checks.txt](checks.txt), tal como salieron). Es la primera vez que pasan las 51 funciones de libcuda que usa la capa de Smooth Motion en macOS 26, en el contexto primario (`img-*`) y en uno propio (`own-*`), y la primera con las partes de paridad y de fallos de página dentro de la tanda.
- El SKIP es `cig`: el Vulkan 620.85.02 de NVIDIA no ofrece `VK_NV_external_compute_queue`, tampoco en Sequoia.
- El INFO es «recursos», con todo explicado: 83 conexiones con el driver del kernel al final, las mismas que en [reinicio32](../cuda-20261225-r32/RESUMEN.md) y en [`cand2`](../cuda-20261228-macos26/RESUMEN.md).
- El registro del kernel no ganó ninguna línea de Xid ni de `assert`. Contador de Xid del RM: 0 antes y después. WindowServer, el mismo proceso.

## 2. Memoria gestionada: arreglada

`mem-managed` da bien sus 1024 palabras en 0,5 ms. Con `cand2` tardó 442,4 ms: `nvidia-uvm` pide 2 MiB seguidos para cada bloque nuevo y macOS recorría toda la memoria del Mac para no encontrarlos ([la causa, medida](../cuda-20261228-macos26/RESUMEN.md#3-memoria-gestionada-la-primera-escritura-en-cada-bloque)). Con `df2e75b2`, que va en el paquete desde `cand10`, nuestra capa contesta al momento que no los hay y `nvidia-uvm` usa trozos de 64 KiB.

La prueba de fallos de página de la misma tanda (`dylib-paginas`: 16 384 páginas, tres vueltas entre el procesador y la tarjeta) no da ninguna palabra mala.

## 3. llama.cpp con las 33 capas en la tarjeta

llama.cpp `b4db4ebf` sin modificar, Qwen3.5-9B Q4_K_M, con la pregunta y las opciones de [la corrida del 28-dic](../cuda-20261228-macos26/RESUMEN.md#2-llamacpp-con-las-33-capas-en-la-tarjeta).

| Corrida | cand13 (31-dic) | cand10 (29-dic) | cand2 (28-dic) | Sequoia (21-dic) |
|---|---|---|---|---|
| Con el impulso de relojes de CUDA | 54,15 t/s | 53,85 | 53,57 y 52,90 | 53,68 y 53,58 |
| Sin él | sin medir | 53,80 | 53,37 y 52,94 | sin medir |
| Con memoria unificada | sin medir | 53,76 | 53,46 | 53,02 |

El mismo texto en todas. `cand10` y `cand13` llevan el mismo NVGRM, y con él el arreglo de la memoria gestionada.

**La prueba se cortó sola después de la primera corrida, al llegar la tarjeta a 70 °C.** El ventilador estuvo parado toda la tanda (47 a 57 °C) y arrancó ya con la carga de llama.cpp, que subió la tarjeta de 57 a 70 °C en 6 segundos (128 W). La causa no es el driver ni CUDA: el ayudante de NVMetrics que hace girar el ventilador desde 50 °C estaba desactivado desde el 30-dic. Isaac lo volvió a activar a las 18:50 UTC. No quedó ningún proceso en la tarjeta ni ningún Xid. Con los ventiladores en marcha, las dos pruebas siguientes no pasaron de 55 °C.

## 4. La prueba de operaciones de llama.cpp

`test-backend-ops test -b CUDA0 -j 4`, del mismo llama.cpp `b4db4ebf` sin modificar: cada operación se hace en la tarjeta y en el procesador, y se comparan. Una corrida, 9,1 minutos (19:22 a 19:32 UTC).

- **24 832 de 24 832**, como en los siete arranques de Sequoia. Es la primera vez en macOS 26.
- Temperatura: 49 °C al empezar, 55 °C como máximo y 48 °C al acabar, con el ventilador hasta el 45 %. La tarjeta volvió al reposo (P8, 10,4 W). Ningún Xid ni `assert`.

## 5. Ollama

El programa que usa su app del escritorio (`v0.40.25`, con [la línea de su rama](../../docs/OTROS-MOTORES.md#ollama)), con su servidor en otro puerto y el mismo modelo, Qwen3.5-9B Q4_K_M, contexto de 2048 (19:20 UTC, un minuto).

- **52,7 t/s** en la segunda respuesta (72 tokens en 1,37 s); en Sequoia, 54,7 (25-dic). Es una corrida en cada sistema: un 4 % no basta para decir que vaya más lento.
- Las 33 capas y los 4861 MiB del modelo, en la tarjeta; Ollama dice que el 100 %.
- 53 °C como máximo. Ningún Xid ni `assert`, y no quedó nada vivo.

## Qué no cubre

Las apps de escritorio de los motores, abiertas y generando texto, y otros modelos. Strata, PolyStrata y Basalt generaron en macOS 26 el 30-dic, en otra prueba.

Los registros en crudo no se han subido. Explicado en [docs/CUDA-UVM.md](../../docs/CUDA-UVM.md#la-tanda-de-cuda) y en [docs/OTROS-MOTORES.md](../../docs/OTROS-MOTORES.md#macos-26).
