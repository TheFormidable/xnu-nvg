# PERF_BOOST de libcuda sobre NVGRM

**Grupo F · 2026-12-04 · Estado: preparado en la rama `claude/k1-cuda-ctx`, desactivado por defecto, sin ejecutar en la
tarjeta.**

## 1. Qué pasa hoy

En `k1cuctx1`, `cuDevicePrimaryCtxRetain` devuelve 304 (`CUDA_ERROR_OPERATING_SYSTEM`). El motivo es una sola petición
que el runtime rechaza:

```
NVG_PERF_BOOST_REFUSED_INPUT flags=0x12 duration=4294967295
```

Es `NV2080_CTRL_CMD_PERF_BOOST` (`0x2080200a`, parámetros `{flags, duration}`) sobre el subdispositivo de libcuda.
Según `ctrl2080perf.h` (RM 620.70.06):

- `flags=0x12` es `CMD_BOOST_TO_MAX` (bits 1:0 = 2) más `CUDA` (bit 4), sin `ASYNC`, `CUDA_PRIORITY` ni `MULTIMEDIA`;
- `duration=0xffffffff` es `NV2080_CTRL_PERF_BOOST_DURATION_INFINITE`: el boost dura hasta que se borra.

Es la misma petición que libcuda hace en Linux al crear el contexto primario. El RM lleva los boosts por cliente. El
ICD pide otra cosa (`flags=0x2`, `duration=2`), y esa ya se acepta desde el Stage 130.

## 2. Qué cambia esta rama

Desde el 18-dic (ox13) el boost de libcuda se reenvía por defecto; `NVG_CUDA_PERF_BOOST=0` lo apaga. Antes iba detrás de `NVG_CUDA_PERF_BOOST=1` (opción `cudaboost` de `k1-cuinit.sh`). Con `=0`, el comportamiento es
exactamente el de antes, y la prueba de host lo comprueba.

- **Se acepta exactamente `{0x12, 0xffffffff}`**, la petición de libcuda, y se reenvía tal cual al RM de NVGRM. No se
  acortan ni se cambian sus valores.
- **Se acepta el CLEAR** (`flags` 0x0 o 0x10, `duration` 0).
- **Cualquier otra combinación sigue rechazada con 95**: otra duración (3600, por ejemplo), los bits `ASYNC`,
  `CUDA_PRIORITY` u otros, la forma del ICD con duración infinita, y un CLEAR con duración.
- **Siguen todas las validaciones de antes**: `flags` de la llamada a 0, tamaño 8, raíz descubierta y sin incertidumbre,
  acceso, NUMA, tarjeta conocida y subdispositivo propio. La respuesta del RM también se verifica (cliente, objeto,
  comando, tamaño y estado), y el estado real del RM vuelve a libcuda.
- **Garantía propia del runtime.** Mientras un cliente tenga un boost CUDA activo, el runtime lo recuerda por raíz
  (`cuda_boost`). Antes de liberar ese subdispositivo, le envía un CLEAR explícito y escribe
  `NVG_PERF_BOOST_CLEAR rc= status=`. Lo hace tanto si el guest libera el subdispositivo como si el runtime lo libera al
  cerrar el fichero. Un CLEAR correcto del propio libcuda apaga la marca.
- **Cada boost aceptado escribe** `NVG_PERF_BOOST_NATIVE rc= status= flags= duration= kind=icd-2s|cuda-until-clear|clear`.
- **Lectura del P-state.** La fase 6 (NVML) imprime ahora `NVML_PSTATE device N: pstate=Pn graphics_mhz= mem_mhz=`, con
  el código de error de cada consulta. Es solo lectura y no cambia el veredicto de NVML. Si NVGRM rechaza la consulta, la
  línea lo dice, y entonces hace falta otra forma de leerlo.

Pruebas de host (`native/tests/test_abi_runtime.sh` completo): pasan.

- `RM_WORKER_PERF_BOOST_FIXTURE` cubre lo siguiente:
  - el rechazo por defecto;
  - la aceptación con la variable;
  - cada forma rechazada;
  - el subdispositivo ajeno;
  - el CLEAR del guest;
  - el CLEAR del runtime antes de liberar el subdispositivo.
- La sonda compila con `-Werror` (`-fsyntax-only`).

## 3. Lo que esto cambia de la política, y es decisión de Isaac

El Stage 130 dejó escrito: *"No indefinite boost"*. Esta rama lo permite, solo con la variable, porque sin ese boost
ningún contexto CUDA arranca sobre NVGRM. Hay que tener en cuenta dos cosas:

- **El cierre limpio y la liberación ordenada están cubiertos** por el CLEAR del runtime.
- **Una muerte del proceso a medias no lo está.** Si el proceso muere sin que el runtime llegue a liberar el
  subdispositivo (SIGKILL o un fallo del propio runtime), NVGRM libera el cliente en el kernel. Que el GSP borre entonces
  el boost no se ve en el código abierto: en GPU dedicada se envía con `NV2080_CTRL_CMD_INTERNAL_PERF_BOOST_SET_2X` y el
  handle del cliente. El código de Tegra tiene un parche para un caso parecido (Bug 5397272: el boost infinito de
  `cudaSetDevice` no se borraba al salir). En el peor caso, la tarjeta se queda en su P-state máximo hasta el siguiente
  arranque. No hay reloj, voltaje ni potencia fuera de lo que el propio RM permite.

Por eso la ronda mide el P-state antes y después, y no se activa por defecto hasta que Isaac lo apruebe y la ronda lo
demuestre.

## 4. La ronda (la ejecuta el hilo del arranque)

Se compila la rama `claude/k1-cuda-ctx` con `bash native/build_inproc.sh`.

```
s148/k1-cuinit.sh k1pst0 6                                # P-state en reposo, antes
s148/k1-cuinit.sh k1cuctx2 4c evtrace,curep=64,cudaboost  # CUDA con el boost reenviado
sleep 20
s148/k1-cuinit.sh k1pst1 6                                # P-state en reposo, después
```

La guarda es la de siempre: Xid, WindowServer y los contadores antes y después.

**Qué se lee:**

1. En `k1cuctx2` aparece `NVG_PERF_BOOST_NATIVE ... kind=cuda-until-clear` con `status=0x0`, y
   `cuDevicePrimaryCtxRetain` pasa. Si el RM devuelve un estado distinto de 0, ese estado es la respuesta, y libcuda lo
   recibe tal cual.
2. En `k1cuctx2` la fase c da `RT_PROBE CUDA_LATENCY AUTO|BLOCKING PASS`, con 1024 de 1024 palabras, y sus latencias.
3. En `k1cuctx2` aparece al final un CLEAR con `status=0x0`, sea `kind=clear` (de libcuda) o `NVG_PERF_BOOST_CLEAR` (del
   runtime). Si libcuda manda un CLEAR distinto del aceptado, saldrá como `NVG_PERF_BOOST_REFUSED_INPUT` con sus valores
   exactos, y el CLEAR del runtime lo cubre.
4. En `k1pst1`, el P-state y los relojes vuelven a los de `k1pst0`. Si no vuelven, el boost sobrevive al proceso: no se
   activa, y se informa.
