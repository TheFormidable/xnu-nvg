# NVGA A4 (D-A12): page-on/off por el copy engine y esperas por callback

> **Histórico** (archivado el 24-dic-2026, antes en `kernel/accel/docs/NVGA-A4-copy-engine.md`). Refleja el diseño o las mediciones de su fecha; no describe el driver actual. Estado vigente: [README](../../../README.md) y [PENDIENTES](../../../docs/PENDIENTES.md).

Estado: **escrito y probado en la nube** (2026-12-05, rama `claude/nvga-ce`, paquete 2 de `nvga-reparto`). Nada de
esto está validado en la tarjeta: el modo por defecto es AUTO, que usa el copy engine si sube y BAR1 si no, y
`NVGA_CAP_HOLDS` no se anuncia hasta que el K1 de §7 pase.

## 1. Por qué

En el 11.º K1 (docs/historico/diseno/NVGA-A3-rm.md §7) la lectura de VRAM por la CPU a través de BAR1 daba **9 MiB/s**: un page-off de una
ventana de 1080p tardaba casi un segundo. El copy engine medido en el 12.º (§7.1 de ese documento, por el ICD) movía
**6–6,8 GB/s** en ambos sentidos. D-A12: page-off y page-on por un canal del copy engine propio de NVGA. Y los holds,
que hoy se sondean (`NVGA_CAP_HOLDS_POLLED`), se despiertan por el callback del semáforo.

## 2. Qué se añade

- **`rm/nvga_ce.c`** (nuevo) y `rm/nvga_rm_int.h` (ayudas privadas compartidas por `nvga_rm.c` y `nvga_ce.c`).
- **`rm/nvga_rm.{h,c}`:** `be_copy` llama a `nvga_ce_copy` salvo en modo BAR1 y cae a la copia por BAR1 de siempre
  (`bar1_copy`) cuando el canal no está. `be_vram_free` desmapea primero la VA del copy engine de esa memoria.
  `sem_release` da de baja los waiters del semáforo antes y después de liberar la superficie. La tabla `sys` gana dos
  campos al final, `wake` y `sleep`: sin ellos el copy engine no sube (UNAVAILABLE en el paso 1) y todo sigue por BAR1.
- **API nueva** (en `nvga_rm.h`, no en el backend del núcleo): `nvga_ce_start`, `nvga_ce_set_mode`,
  `nvga_rm_sem_arm(sem_ref, value)`, `nvga_rm_sem_disarm(sem_ref, value)`, `nvga_rm_sem_wait`, `nvga_ce_test_callback`.
- **NVGAControl:** selector `NVGA_SEL_SELFTEST_CE` (0x102, `nvga_selftest.h`) y `nvga_ctl ce [MiB]`. El kext pone en
  ioreg `nvga-ce-state`, `nvga-ce-init-step` y `nvga-ce-init-status`.
- **`struct nvga_backend` no cambia** y `nvga_abi.h` tampoco. `copy()` sigue siendo síncrona.

## 3. El canal (la receta de NVKMS por las rm ops)

Todo pasa por las rm ops del cliente RM de NVGA, en el hilo que llama, como en A3. La receta es la del canal del kernel
de NVKMS (`nvidia-push-init.c`, `nvkms-difr.c`) y la memoria del sistema se pide como la pide UVM:

| paso (`init_step`) | qué |
|---|---|
| 1 SYS | la tabla `sys` trae `wake` y `sleep` |
| 2 CLASSES | host CA6F/C96F/C86F/C56F, CE CAB5/C9B5/C8B5/C7B5, usermode C661 (lista de clases del device) |
| 3 ENGINE | el primer copy engine que no es GRCE y lee y escribe sysmem (`GET_ENGINES_V2` + `CE_GET_CAPS_V2`) |
| 4 COHERENCE | `BUS_GET_INFO`: sin coherencia no hay copy engine (UNAVAILABLE) |
| 5 VA | `NV01_MEMORY_VIRTUAL` {0,0,0}: la VA del device, para `MAP_MEMORY_DMA` |
| 6 USERMODE | C661 bajo el subdevice con `bBar1Mapping`, 64 KiB mapeados; doorbell en 0x90 |
| 7 NOTIFIERS | 4 KiB de sysmem con caché |
| 8 ERROR_CTXDMA | `NV01_CONTEXT_DMA` MAPPING_KERNEL\|HASH_TABLE_DISABLE, límite 11*16-1 |
| 9 PUSHBUFFER | `NV50_MEMORY_VIRTUAL` + 64 KiB de anillo y 512×8 de GPFIFO en sysmem WC, sin snoop |
| 10 USERD | LOCAL_USER VIDMEM 4 KiB sin caché, PERSISTENT_VIDMEM |
| 11–15 | canal bajo el device, BIND, SCHEDULE, USERD mapeado, token de trabajo (`notifier[3].info32`) |
| 16–17 CE_OBJECT, CLASS_ENGINE | objeto CE bajo el canal (NVB0B5 v1) y su `classEngineID` para SET_OBJECT en la subcanal 4 |
| 18–20 TIMELINE, SEMSURF, BIND_SEMSURF | un `NV_SEMAPHORE_SURFACE` propio de 64 bits, ligado a `NV2080_NOTIFIERS_CE(i)` |
| 21 STAGING | dos buffers de 8 MiB en sysmem (si no hay, 4, 2 y 1 MiB) |
| 22 FIRST_PUSH | una liberación del timeline que tiene que volver |

En Hopper y posteriores la entrada 0 del GPFIFO es la de control PB_EXTENDED_BASE. Si cualquier paso falla se deshace
todo lo creado y el estado queda UNAVAILABLE con el paso y el estado del RM: la copia sigue por BAR1.

Cada trozo de copia es `OFFSET_IN/OUT`, `LINE_LENGTH_IN` y `LAUNCH_DMA` 0x04000186 (no segmentada, FLUSH a sysmem,
pitch, VA virtual, sin PLC), y después la liberación del timeline (SEM_EXECUTE 0x01100001: release, WFI, 64 bits) y un
`NON_STALL_INTERRUPT` para que el RM avise a los waiters. El GPFIFO se escribe, `sfence`, GPPut en USERD+0x8c y el
token al doorbell. Si el anillo o el GPFIFO darían la vuelta, primero se espera todo el timeline.

## 4. Page-off y page-on

El copy engine no ve las páginas de la IOSurface: copia entre la VRAM del plano y los dos buffers de staging, y el kext
copia staging ↔ IOSurface con el `sys.copy` de siempre (como el staging de la referencia). Los dos buffers van en tubería: el
copy engine llena uno mientras la CPU vacía el otro. La VA de la VRAM se mapea en la primera copia y se guarda en la
tabla de memorias hasta `vram_free`. El canal sube en la primera copia (o con `nvga_ce_start`), no al abrir el RM.

Modos (`nvga_ce_set_mode`): **AUTO** (por defecto: copy engine si está READY, BAR1 si no), **BAR1** y **CE** (solo el
copy engine, para el selftest; si no está, error en vez de BAR1).

## 5. Esperas y holds

Cada espera registra un `REGISTER_WAITER` sobre la superficie y el índice, con un `NVOS10_EVENT_KERNEL_CALLBACK_EX` que
vive en `rm->waiter[]` (16), nunca en la pila. El callback sube `rm->gen` y llama a `sys.wake`; el que espera duerme en
`sys.sleep(gen, visto, ns)` (en el kext: `assert_wait_timeout` + `thread_block`, KPI públicos). Hay sondeo de respaldo
cada 1 ms con callback y cada 100 µs sin él, y se cuenta qué despertó cada espera (`wake_callback`, `wake_poll`,
`already`). Un waiter que el RM no deja dar de baja (callback en vuelo) queda huérfano y lo libera su callback.

Para los holds, `nvga_rm_sem_arm(sem_ref, value)` deja el waiter registrado y se vuelve: el callback despertará al
núcleo. Desde 8143135 varios holds comparten un `sem_ref` por semáforo, así que cada hold desarma **su** valor
(`nvga_rm_sem_disarm(sem_ref, value)`, uno por llamada) antes de su `sem_unref`. El último `sem_unref` da de baja lo que
quede antes de liberar la superficie.

## 6. Fallos

- Un trozo tiene 2 s. Si el timeline no llega, o el notifier de error del canal trae un estado, el canal pasa a
  **BROKEN**: esa copia y las siguientes van por BAR1 y **no se libera nada del canal** (la GPU podría seguir
  escribiendo en esa memoria). El paso y el estado quedan en ioreg.
- La copia se hace dentro del lock de la familia, como la de BAR1. Con el canal sano tarda lo que la copia; en el peor
  caso duerme 2 s por trozo antes de caer a BAR1.
- Nada se simula: sin canal real, BAR1; sin callback real, sondeo (y `NVGA_CAP_HOLDS_POLLED`).

## 7. Prueba en la tarjeta (K1)

1. **Mac, solo compilar:** `kernel/accel/control/build_kext.sh vendor-local/ogkm620 OUT`. Comprueba con
   kmutil símbolos, globales (D-K23), FPU/SSE y marcos de pila; ahora compila también `rm/nvga_ce.c` y
   `nvga_ctl_ce.c`. `kernel/accel/kext/build_kext.sh` también compila `nvga_ce.c` (si no, no enlaza).
2. **Arranque K1** con `nvga=1` y NVGAControl inyectado desde el stick (`k1_usb.sh ... --nvga OUT`).
3. **Isaac con sudo:** `sudo nvga_ctl ce 40` y `sudo nvga_ctl ce 256`. Cada paso imprime PASS/FAIL:
   SELFTEST_CE, RM abierto, canal (clases, engine, staging), callback del semáforo por SET_VALUE, VRAM, BAR1 ida y
   vuelta, **CE page-off que lee lo escrito por BAR1**, **CE page-on que BAR1 relee**, tiempos y GB/s frente a BAR1, y
   cómo acabó cada espera.
4. `ioreg -l -w0 | grep nvga-ce`: estado 1 (READY), paso 22.
5. Se puede repetir sin reiniciar. Buscar Xid en el log del kernel.

**Criterio:** los dos tamaños PASS, 0 Xid, page-off por el copy engine ≥ 1 GB/s, y las esperas despertadas por
callback (`wake_callback` > 0, `timeouts` 0). Solo con eso el integrador cambia `NVGA_CAP_HOLDS_POLLED` por
`NVGA_CAP_HOLDS` en la familia.

Desde el 15.º K1 las dos rondas de `ce` van dentro de `sudo nvga_ctl all` (`--ce 40,256` por defecto; ver
docs/historico/diseno/NVGA-A4-superficies.md §9.5): mismo criterio por ronda, y un Xid o un TIMEOUT en `ce` dejan `flip` sin correr. El
registro de SELFTEST_CE y los criterios de `nvga_ctl ce` se prueban en el host con `host/ctl/run_ctl_host.sh` (un
`timeouts` distinto de 0 da FAIL); el copy engine en sí solo en la tarjeta.

## 8. Integración en la familia y despertar de holds en el núcleo

- **d724ab7 (integrador):** `kext/nvga_surf.cpp` ya trae `wake`/`sleep`. La familia copia por **BAR1 por defecto**
  (lo validado). AUTO solo se activa con el boot-arg `nvgace=1` hasta que pase el K1 de §7. ioreg `nvga-copy-mode`
  dice qué modo hay.
- **Ops `sem_arm`/`sem_disarm` del backend** (aditivos, al final de `struct nvga_backend`, opcionales):
  - El núcleo arma al aceptar ARM y ARM_FD (`hold_wait_on`). Si el backend dice que no (ya alcanzado, sin callback,
    sin waiter libre), el hold solo se sondea como antes.
  - Lo que decide si está listo sigue siendo `sem_read`: el despertar solo dice cuándo mirar.
  - `hold_free` desarma por valor antes de cualquier otra cosa: listo, CANCEL, timeouts, `nvga_task_gone` y la
    retirada del plano. También desarma si `sem_ref` está prestado a un flip de `flip_wait`: el waiter es del hold, y
    el flip suelta la referencia después.
  - Contadores `holds_armed_callback` y `holds_polled` en `nvga_stats`.
- **En el backend RM**, `be_sem_arm` está apagado hasta `nvga_rm_sem_wakeups(rm, 1)` y nunca funciona sin
  `sys.wake`. Así el kernel que no ha validado REGISTER_WAITER en la tarjeta sigue sondeando. La familia lo enciende
  con el mismo criterio que el copy engine.
- Quién duerme sobre `rm->gen` (el present worker) es del paquete 3.
- La copia en dos fases queda aparcada: con BAR1 por defecto, los 2 s por trozo no afectan a la familia.

## 9. Pruebas de host

`rm/host/test_nvga_ce.c` es un doble del RM que también hace de GPU: decodifica el GPFIFO y los métodos al tocar el
doorbell. Comprueba los parámetros exactos de cada paso de §3, las 17 palabras del primer push, 1500 copias con vuelta
del anillo, el sondeo sin callbacks, BROKEN por cuelgue y por notifier de error, UNAVAILABLE en cada paso, y los holds
(armar, desarmar por valor, huérfanos, y los ops del backend con y sin `nvga_rm_sem_wakeups`).
`sh kernel/accel/rm/host/run_rm_host.sh /tmp/ogkm620`: rm 118/118, ce 3338/3338. En el núcleo, `test_hold_wakeups`
(`host/test_nvga_core.c`) comprueba con un backend falso el orden armar → desarmar → soltar en cada salida del hold,
incluido el préstamo a un flip. `run_host.sh`: núcleo 184/184.
