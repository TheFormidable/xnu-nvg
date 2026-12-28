# CUDA y llama.cpp en macOS 26.7.5 (28-dic-2026, 620.85.02)

Primera vez de CUDA en macOS 26. RTX 5050, paquete `cand2` (compilado desde `a25e76f6`), con el cerrojo de la GPU. Isaac dio su visto bueno para este arranque a las 20:48 UTC y lanzó él la primera corrida. La copia que corrió las pruebas es ese mismo commit, de modo que el runtime probado es el del paquete.

**Resultado: igual que en Sequoia.** La tanda pasa entera, y Qwen3.5-9B con las 33 capas en la tarjeta va a 53,2 t/s (53,7 en Sequoia) y escribe el mismo texto.

## 1. La tanda de CUDA

`tools/tanda/70-cuda.sh DIR api,dylib,vk,optix,managed`, una corrida, 135 s (22:37 a 22:40 UTC).

- 47 PASS, 0 FAIL, 0 SKIP, 1 INFO ([checks.txt](checks.txt), tal como salieron). Son las mismas comprobaciones que en [reinicio32](../cuda-20261225-r32/RESUMEN.md) menos la parte `img` (lo que usa de CUDA la capa de Smooth Motion), que no se pidió: en macOS 26 está sin pasar.
- El INFO es «recursos», con todo explicado: 83 conexiones con el driver del kernel al final, las mismas que en reinicio32.
- Ninguna línea nueva de Xid ni de `assert` en el registro del kernel. Contador de Xid del RM: 0 antes y después.

**Una diferencia, sin explicar:** la comprobación corta de memoria gestionada (`mem-managed`) da bien sus 1024 palabras, pero tardó 442,4 ms. En las cuatro tandas de Sequoia que están en el repositorio tardó 2,7, 14,9, 20,3 y 23,3 ms. llama.cpp con la memoria unificada carga y genera a su velocidad normal (abajo), así que no se nota ahí. Una sola medida.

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

## Qué no cubre

`test-backend-ops`, los otros cuatro motores, las apps de escritorio, otros modelos y la parte `img` de la tanda: sin pasar en macOS 26.

Los registros en crudo no se han subido. Explicado en [docs/CUDA-UVM.md](../../docs/CUDA-UVM.md#la-tanda-de-cuda) y en [docs/OTROS-MOTORES.md](../../docs/OTROS-MOTORES.md#macos-26).
