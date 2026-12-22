# Latencia submit → fence sobre NVGRM (CUDA, NVX y NGX)

**Grupo F · 2026-12-04 · Estado: preparado, sin ejecutar.** El objetivo es medir, antes y después del arreglo de NVGRM
para el evento non-stall que se pierde, cuánto tarda un trabajo enviado a la GPU en dar su fence. También responde si
libcuda espera sus fences por la misma ruta de eventos RM.

## 1. Lo que ya dicen los logs (sin ejecutar nada nuevo)

La sonda ya imprime `LABEL: submit -> fence X ms` en cada envío. `s148/fence_latency.py` compara el 12.º K1 (`k1leak1`)
con el stick (`ngx3e`):

| grupo | NVGRM k1leak1 (3 ciclos) p50 / p99, >=5 ms | stick ngx3e p50 / p99, >=5 ms |
|---|---|---|
| NGX SR/DLAA create | 10,20 / 10,56 ms, 15 de 15 | 0,43 / 1,76 ms, 0 de 5 |
| NGX SR/DLAA eval | 10,17 / 21,57 ms, 39 de 39 | 4,62 / 6,26 ms, 4 de 13 |
| NGX RR eval | 30,64 / 32,27 ms, 48 de 48 | 6,47 / 7,28 ms, 16 de 16 |
| NGX FG/MFG eval | 10,62 / 30,44 ms, 15 de 15 | 3,94 / 6,11 ms, 2 de 5 |
| NVX PTX (1 muestra) | 0,08 ms | — |
| ray query (1 muestra) | 10,10 ms | — |

En NVGRM, todas las esperas de NGX caen en múltiplos de unos 10 ms (10, 20, 30), y el tiempo de GPU de esas mismas
evaluaciones es de 1,4 a 1,5 ms (líneas `stats: ... gpu=`). Eso es más que 1 de cada 5. Lo compatible con estos datos
es que la espera nunca la despierta el evento: termina por un plazo de unos 10 ms y vuelve a mirar el semáforo. El
kernel NVX de 0,08 ms no llega a dormir. Con una sola muestra de NVX no se puede decir más; por eso la ronda la repite.

Las esperas del ICD usan objetos `NV01_EVENT_OS_EVENT` con índice `0x38000023`
(`SUBDEVICE_SPECIFIC|WITHOUT_EVENT_DATA|NONSTALL_INTR`, notificador 35): 170 en `k1leak1`. El guest las espera con
`ppoll` → `nvg_guest_poll` → `nvg_vfd_event_poll` → selector 6 de xnvg, la ruta que arregla el hilo del arranque.

## 2. Lo que añade esta rama (`claude/k1-fence-latency`)

- **`NVG_EVENT_TRACE=1`** (opción `evtrace`). Una línea `NVG_EVENT_POLL` por cada poll del guest sobre ficheros de
  evento RM, con:
  - la dirección de retorno del guest;
  - el número de ficheros RM y de descriptores del host;
  - el plazo que pide el guest;
  - cuántos estaban listos y el tiempo esperado.

  Solo observa y no cambia la espera. El analizador resuelve el módulo que llama con las líneas `mapped NAME base= span=`
  del cargador. Así queda medido qué biblioteca espera (el ICD, libcuda o NGX), con qué plazo y si el evento llegó
  (`ready`) o la espera terminó vacía.
- **Fase `c` de la sonda: CUDA por su API de driver.** Usa el mismo kernel PTX de P5, lanzado `NVG_CUDA_REPEAT` veces
  (64 por defecto) sobre el contexto primario:
  - primero con `CU_CTX_SCHED_AUTO`, que con 12 hilos lógicos suele girar;
  - después con `CU_CTX_SCHED_BLOCKING_SYNC`, que obliga a libcuda a dormir.

  Mide `cuLaunchKernel → cuStreamSynchronize` en la CPU y el tiempo de GPU con eventos CUDA, y comprueba las 1024
  palabras. Resume con `RT_PROBE CUDA_LATENCY MODE PASS|FAIL ... p50 p99 max ge5ms`.
- **`NVG_NVX_REPEAT=N`** (opción `nvxrep=N`). Repite el kernel NVX de P5 N veces, para tener percentiles de verdad.
- **`s148/fence_latency.py LOG [LOG_DESPUÉS]`**. Para cada grupo y ciclo de NGX da n, p50, p99, máx y cuántas muestras
  llegan a 5 ms o más. También da las esperas por módulo y plazo y, con dos logs, el antes y el después. El resumen de
  `k1-cuinit.sh` ya lo incluye.

Pruebas de host: `test_guest_events`, `test_signal_bridge`, `test_guest_eventfd` y `test_rm_register` pasan, con y sin
`NVG_EVENT_TRACE=1`. La sonda compila (`-fsyntax-only` con `-Werror`). El analizador está probado con un log sintético y
con los logs reales de arriba.

## 3. La ronda

Rama `claude/k1-fence-latency`: `stage149-nvgrm` b48f06c, más el PR 39 y lo anterior. Se compila con
`bash native/build_inproc.sh`, que también compila `nvg-exec-child`.

```
# antes del arreglo (este mismo K1, si hay ventana)
s148/k1-cuinit.sh k1lat0 34c7 cycles=3,evtrace,nvxrep=64,curep=64
# después del arreglo (el K1 con el NVGRM nuevo)
s148/k1-cuinit.sh k1lat1 34c7 cycles=3,evtrace,nvxrep=64,curep=64
python3 -I s148/fence_latency.py s146/runs/s148-k1lat0/probe.log s146/runs/s148-k1lat1/probe.log
```

La guarda es la de siempre: Xid, WindowServer y los contadores antes y después. Si falla, la ronda no cuenta.

**Qué se lee:**

1. **El arreglo funciona** si en `k1lat1`:
   - las esperas de NGX dejan de agruparse en múltiplos de 10 ms;
   - la mediana de SR/DLAA eval se acerca al tiempo de GPU más el coste del envío (en el stick, unos 4,6 ms);
   - en las líneas `NVG_EVENT_POLL` del ICD domina `ready=1` y desaparecen las esperas vacías que acaban en el plazo.

   Si sigue habiendo esperas vacías, su número y su plazo dicen al hilo del arranque cuántos eventos se pierden aún.
2. **libcuda**, con la fase `c`:
   - si en modo `blocking` aparecen `NVG_EVENT_POLL` con `libcuda.so` como llamador, espera por la misma ruta de eventos
     RM y el arreglo le afecta;
   - si no aparecen y aun así sincroniza, libcuda espera por otra vía (giro sobre memoria o un hilo propio), y lo dirá el
     tiempo medido;
   - en modo `auto` se espera giro, sin polls.

   No se da nada por supuesto: lo que digan las líneas es la respuesta.
3. **La sonda sigue en PASS:** CUDA_LATENCY con 1024 de 1024 palabras en los dos modos, y NVX, ray query y los 3 ciclos
   de NGX como en `k1leak1`, con descriptores estables.

Los FPS no entran aquí. Es latencia de sincronización, no rendimiento de juegos.

## 4. Resultado: el arreglo en la tarjeta (12.º K1, 2026-12-04)

**Causa.** El adaptador de usuario xnvg-v1 (`native/rmt_xnvg.c`) no llevaba la cuenta de los eventos non-stall por
conexión. Cuando el aviso de GPU terminada llegaba mientras el proceso dormía en la espera del kernel, esa espera
consumía el aviso y el siguiente muestreo no lo veía: uno de cada cinco submits esperaba el plazo de 10 ms del ICD.

**Arreglo.** 4be7345 y e503ac1 en `claude/nvgrm-k1`: un contador por conexión (hasta 1024 ficheros de evento por
proceso; una línea `NVG_XNVG_EVENT_TABLE_FULL` si se llena). Solo cambia el lado de usuario; el kext no cambia. Nada
se sintetiza: el contador solo avanza cuando el kernel devuelve 0. Prueba de host: `native/tests/test_rmt_xnvg_count.c`
(en `native/tests/test_rmt_table.sh`).

**Medido en la RTX 5050 sobre NVGRM:**
- lat12b: 291 polls ready y 0 por plazo; mediana 0,018 ms, p90 de 10,17 a 0,037 ms (un pico aislado de 3,1 ms).
- g3d12b: 9/9 escenas a 0,107–0,144 ms por submit (antes ~10,1 ms); copias de 4 KiB / 64 KiB / 1 MiB / 8 MiB en
  0,08 / 0,10 / 0,40 / 2,62 ms; 100/100 ciclos con el inventario de objetos RM estable; 4999/4999 descriptores
  cerrados; 0 Xid.
- CUDA: el kernel PTX de prueba pasa de 10,2 a 0,06 ms. Con la GPU saturada, DLSS en NVGRM va a la par que con el RM
  de reference driver.
