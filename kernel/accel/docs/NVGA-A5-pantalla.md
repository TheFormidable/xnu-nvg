# NVGA-A5. Flips de NVGA en pantalla

> **Nota (22-dic-2026):** Documento de diseño de principios de diciembre: explica por qué está hecho así, pero sus frases sobre lo que falta o no se ha probado ya no valen. El estado actual está en el [README](../../../README.md) y lo que falta en [PENDIENTES](../../../docs/PENDIENTES.md).

**Paquete 3 del reparto de NVGAccelerator** (`/mnt/project-files/nvga-reparto/PAQUETES.md`) · **Rama:**
`claude/nvga-present` sobre `claude/nvga-a4-referencia-reuse` (8143135) · **Estado:** compilado y probado en la nube; nada
cargado ni ejecutado en la tarjeta. Nada de este documento es operativo hasta su validación física.

Leyenda (la del doc 0): **[DF]** demostrado físicamente, **[DC]** demostrado en CPU, **[C]** leído en código o en el KC,
**[H]** hipótesis, **[P]** pendiente.

Objetivo: un display pipe de la familia cuyas transacciones acaban en flips de NVGDisplay en la RTX 5050, en vblank y sin
tearing, con superficies del tamaño exacto del modo activo, en BGRA8, RGBA16F y RGB10A2, y con la espera del semáforo del
escritor hecha por el hardware de pantalla, sin espera de CPU en la ruta del frame.

## 1. Piezas

| pieza | dónde | qué hace |
|---|---|---|
| adopción RM | `rm/nvga_rm.c` (`nvga_rm_adopt`) | duplica en el cliente RM de NVGA memoria de vídeo de otro cliente del kernel (la de scan-out de NVKMS) y la mete en la tabla de NVGA |
| núcleo | `src/nvga_core.{h,c}` | asignación de VRAM según el plano, `flip_wait` sobre el semáforo del único escritor, flips abandonados (`flip_failed`) y `nvga_present_off` |
| capa C de presentación | `kext/nvga_present_core.{h,c}` | backend en C puro: formatos, si un plano sirve de scan-out, orden de liberación, importaciones de semáforos con recuento, dones e invalidación |
| capa kext | `kext/nvga_present.cpp` | `NVGADisplayPipe`, ranuras de `NVGADisplayMachine`, el work loop de presentación, puente con NVGFramebuffer |
| ABI 1.2 | `include/nvga_abi.h` | `NVGA_SEL_PRESENT_SUBMIT = 7` (solo root) para `nvga_ctl flip`; `PRESENT_STATS` ya existía |
| ganchos | `kext/nvga_surf.cpp`, `kext/nvga_gate.cpp` | una línea cada uno: adjuntar el backend al abrir la GPU, despachar los dos selectores, armar por `setProperties`, parar alrededor de `a4_stop` |
| prueba en tarjeta | `control/nvga_ctl_flip.c` | `nvga_ctl flip [frames]` (§9) |
| pruebas de host | `host/test_nvga_present.c` (104/104), núcleo 160/160, rm 118/118 | |

`kext/nvgfb_export.h` es copia de la cabecera de NVGFramebuffer (PR #52, 55debb5), con comentario de procedencia.

## 2. Memoria de scan-out: KAPI SCANOUT + DUP

NVKMS solo hace flip de memoria que él conoce. NVGA no inventa una ruta: la memoria de scan-out se asigna por KAPI
(`allocateMemory` con `NVKMS_KAPI_ALLOCATION_TYPE_SCANOUT`, el mismo device KAPI de NVGFB), se registra en NVGFB con
`nvgfb_memory_rm` para conocer su handle RM, y NVGA la adopta con `nvga_rm_adopt` (NV04 DUP_OBJECT a su cliente). Desde ahí
es un plano NVGA más: grants, holds, export por fd, page-off.

**Pool [DC].** La asignación KAPI no puede hacerse bajo el lock de la familia (§4). El work loop asigna por adelantado, sin
lock, dos memorias de cada tamaño que un plano del modo actual puede pedir (BGRA8 y, si la cabeza lo admite, RGBA16F,
pitch alineado a `pitch-align` y redondeado a 4 KiB) más los tamaños exactos que los planos han pedido. Bajo el lock,
`op_kalloc` toma una entrada del pool cuyo tamaño sea ≥ el pedido y < pedido + 1 MiB. Si no hay, apunta el tamaño en
`want[]`, despierta al work loop y el plano se crea con memoria normal (cuenta `pool-misses`; ese plano no podrá ir a
pantalla, `flip-not-scanout`). Al cambiar de modo, las entradas del pool que ya no sirven se liberan.

**Orden de liberación [DC]:** primero el DUP de NVGA (y su entrada en la tabla RM), luego `nvgfb_forget` (se reintenta mientras
devuelva `NVGFB_ERR_SURFACE_BUSY`, es decir, mientras la memoria esté en pantalla o en un flip en vuelo) y por último
`freeMemory` de KAPI. El forget también se difiere: `op_forget` responde busy la primera vez, el work loop llama a
`nvgfb_forget` y marca la entrada `forget=2`, y `nvga_pres_reap` la libera en la pasada siguiente.

**0.5.9 (bucle del 15.º K1):** un flip aceptado por NVGFB cuyo done nunca llegó dejó `nvgfb_forget` en busy para siempre.
Como `nvga_pres_reap` corre en cada pasada y tanto `forget_or_wait` como `op_forget` hacían `kick` en cada reintento busy,
el work loop giró a ~1,7 M pasadas/s (fail-safe de 1 s a prioridad fija). Ahora solo despierta la primera petición, que entra
en FORGETTING o pasa a `forget=1`. Si NVGFB dice busy, la entrada queda aparcada (`forget=3`). Se vuelve a preguntar tras un done, o con
el temporizador cada `PS_FORGET_RETRY_MS` (100 ms), nunca por un kick propio. ioreg: `nvgfb-forget-parked`. La memoria en pantalla
no se libera sin el sí de NVGFB.

**0.5.10 (NVGFB PR #142):** NVGA pide la tabla de NVGFB con el tamaño nuevo, que trae `cancel`. Si NVGFB es anterior y
responde Unsupported, la pide con `NVGFB_EXPORT_TABLE_SIZE_V2` y se queda sin cancel. Un flip que NVGFB aceptó y que no da done en
`PS_FLIP_CANCEL_MS` (1 s) se cancela una vez. El done llega después desde NVGFB, con -2, o con -1 si pasan 120 vblanks. No se libera
nada solo por cancelar: el forget sigue aparcado hasta que NVGFB lo suelte. ioreg: `nvgfb-flip-cancels` y `nvgfb-flip-cancel-failed`.
En el 15.º la causa más probable es la espera del semáforo del productor, porque el timeline de nvga_ctl murió. Queda pendiente comprobar
que un SET_VALUE sobre el objeto original dispara el waiter que NVKMS registra sobre su import (`producer-callbacks` en `nvgfb-flips`).

**0.5.11 (16.º K1):** desde 0.5.9 el núcleo pide max(plano, `nvga_vram_min`), que a 1080p son 8847360 B, pero el pool de reservas de
NVKMS seguía dimensionado con el modo (8294400). Así ningún plano tomaba reserva (`scan-allocs` 0, `pool-misses` 2) y flip no tenía
scanout. Ahora `ps_pool_size` dimensiona el pool igual que `ensure_vram`. Además, la vuelta a casa (flip home) también se cancela tras 1 s sin done (en el 16.º una quedó pendiente más de 2700 vblanks).

**0.6.3 (23.º K1):** WindowServer compone pero CoreDisplay dice "Unable to find display pipe for IOFB service" y no abre
ningún cliente de display pipe. La pipe de la familia no es un IOService (no sale en ioreg); `IOAccelDisplayPipe::init`
(25G342 0x49358, al que llama el init heredado) escribe en el IOFramebuffer `IOAccelTypes` (ruta del acelerador en el plano
IOService), `IOAccelIndex` (índice de la pipe) e `IOAccelRevision` 2, y copia `IOCFPlugInTypes` del acelerador. `nvga-present`
publica ahora `pipes` (por pipe: clase, proveedor y regid del framebuffer y esas propiedades tal como están), `accel-path`,
`pipe-no-surface` y `pipe-full`. Solo lectura.

**0.6.4 (23.º K1, causa del blanco):** WindowServer construye su GPU una sola vez, al arrancar (en el 23.º, a las 02:16, sin pipe
ni capacidades), y CoreDisplay solo entonces mapea cada IOFramebuffer a su display pipe: "Unable to find display pipe for IOFB
service" para la pipe creada después por `present on`. Un relogin no reinicia WindowServer. Con el boot-arg `nvgadesk=1`, la
primera publicación de NVGFramebuffer arma Metal y la pantalla desde el kernel (thread call, una vez por arranque): el mismo
camino que `nvga_ctl metal on` y `present on` sin la comprobación de root, con la tabla de NVGFramebuffer pedida otra vez hasta
30 s. ioreg `nvga-desk` en el acelerador. Sin el boot-arg no cambia nada.

**0.6.5 (24.º K1):** con 0.6.4 + `nvgadesk=1` + NVGFB 8e72a56 el arranque se colgó a los ~37 s, sin pánico ni líneas de NVGA.
El thread call de 0.6.4 armaba en cuanto se publicaba NVGFramebuffer, con su apertura todavía en curso, y el barrido y el
cambio de modo de la familia podían cruzarse con ella. Ahora no se arma nada hasta que la tabla de exportación de NVGFramebuffer
responde con su dispositivo (se pregunta cada 100 ms, hasta 60 s); después espera 1 s más. Si no responde, se rinde y no arma
(`nvga-desk` = "gave up"). Es una hipótesis: el arranque sin `nvgadesk` separa las causas.

## 3. Formatos

| IOSurface | NVKMS (opaco primero, luego con alfa) | bytes/px |
|---|---|---|
| `BGRA` | X8R8G8B8 / A8R8G8B8 | 4 |
| `RGBA` | X8B8G8R8 / A8B8G8R8 | 4 |
| `RGhA` | RF16GF16BF16XF16 / RF16GF16BF16AF16 | 8 |

Se elige la variante que la cabeza anuncia en `formats` (bitmask de NVKMS que da `nvgfb_head_info`). Un plano es de
scan-out si es pitch-linear, del tamaño exacto del modo, con `bytes_per_row ≥ width × bpp` y múltiplo de `pitch-align`.

**RGB10A2 (P8).** Metal `RGB10A2Unorm` (palabra LE de 32 bits, rojo en los bits 0–9, alfa en 30–31) es
A2B10G10R10/X2B10G10R10 de NVKMS, y la tabla ya lo mapea (opaco primero, 4 B/px). Lo que falta saber [P] es qué FourCC
de IOSurface le da CoreAnimation en esta máquina; la sonda `nvgmetal_present` de NVGMetal lo imprime (línea
`layer-format`). Hasta entonces no se adivina: root lo nombra con `setProperties {"nvga-present": {"rgb10a2-fourcc":
"XXXX"}}` (número o cadena de 4 caracteres; 0 lo olvida; se rechaza una FourCC que la tabla ya usa y `'l10r'`).
`'l10r'` (ARGB2101010 LE, rojo arriba, Metal `BGR10A2Unorm`) sigue sin equivalente en NVKMS 620.70.06 y se rechaza.
**RGBA16F** (`'RGhA'`, 8 B/px) ya estaba en la tabla y en el pool; P8 añade las pruebas de pitch.
`plane_geometry` (nvga_surf.cpp) no filtra formatos: copia la FourCC de la IOSurface; el filtro de scan-out es
`nvga_pres_scanout_plane`.
Los `static_assert` de `nvga_present.cpp` fijan los valores de NVKMS que usa la tabla.

## 4. Locks: lo que se leyó en el KC y el diseño que sale de ahí

**[C] (KC 25G342):**

- `IOAccelLegacyDisplayMachine::display_mode_will_change` toma `accel+0x88` (el lock de la familia, `IOLockLock`) y
  `lock_busy` desde notificaciones del framebuffer, es decir, con la gate del controlador de IOGraphics tomada.
- Todas las exportaciones de NVGFB que tocan estado (`flip`, `forget`, `memory_rm`, `head_info`) entran por
  `fGate->runAction` en ese mismo work loop del controlador.
- Llamar a NVGFB con el lock de la familia tomado es, por tanto, un abrazo mortal posible. **NVGA nunca llama a NVGFB con
  `fam_lock`.**
- `callPlatformFunction("nvgfbExportPointers")`, `kapi_device`, `kapi_table` y `set_invalidate` no toman la gate. Los
  callbacks `done()` e `invalidate` corren en la gate.

**Orden:** `fam_lock → kapi_lock → lock` (hoja). La gate no se toma nunca bajo ninguno de ellos.

**Work loop propio.** `nvga_present.cpp` tiene un `IOWorkLoop` con un `IOInterruptEventSource` (kick) y un
`IOTimerEventSource`. Todo lo que habla con NVGFB o KAPI ocurre ahí, sin locks de la familia. Las operaciones que el núcleo
pide bajo `fam_lock` (`op_flip`, `op_forget`, `op_kalloc`, importaciones) solo encolan y despiertan. `ps_run` hace hasta
4 pasadas:

1. invalidación pendiente (bajo `lock`); bind (`kapi_device` + `set_invalidate` una vez); refrescar la cabeza;
2. bajo `fam_lock`: procesar dones (home → `nvga_present_off`; si no, vblank o `flip_failed`), reap, tick de cada cabeza,
   recoger importaciones pendientes, barrer registros de pipes, calcular si algo espera;
3. sin locks: flips (home con memoria NULL), forgets, importaciones; luego `fam_lock → nvga_pres_imported`; luego pool;
   luego señalar a los pipes;
4. timer de 1 ms mientras algo espere; publicar `nvga-present` en ioreg como mucho cada 500 ms.

**P8, `nvgace=1` (`nvga-hold-wakeups` = callback):** si cada frame en espera espera solo a holds armados con waiter
del RM (`nvga_pres_waits_woken`), el worker no mira cada 1 ms: marca `on_gen` y pone un timer de respaldo de 16 ms;
`sys_wake` de nvga_surf.cpp llama a `nvgak::present_wake`, que despierta al worker. Lee `rm->gen` antes de la pasada
para no perder un despertar que llegue durante ella. Con un hold sin armar o sondeado, o sin `nvgace`, el bucle de 1 ms
de siempre. El estado de `ps_run` vive en estático (solo lo ejecuta el work loop): su marco baja de ~1,5 KiB a <200 B.

Los callbacks de NVGFB (`done`, `home_done`, `invalidate`) solo meten en un anillo de 32 entradas y despiertan.
Un flip que NVGFB rechaza vuelve como done sintético con estado -1 (abandonado). La pila más grande es `ps_run`, ~1,5 KiB.

## 5. Semáforos: del sem_ref al hardware de pantalla

El núcleo decide `flip_wait` cuando el plano tiene un único escritor con hold vivo: el flip se pide con
`(semaphore surface, índice, valor)` y NVKMS programa la espera en el canal de pantalla, sin CPU.

- El sem_ref de NVGA es memoria RM; NVKMS necesita su propio import. El work loop llama a KAPI
  `importSemaphoreSurface` con `{hClient, hSemaphoreSurface, semaphoreSurfaceSize = round4K((índice+1) × stride)}`
  (struct espejo de 16 B con `static_assert`, porque `nvkms-kapi-private.h` arrastra cabeceras que el ogkm disperso no tiene).
  **[H]**: que KAPI acepte la llamada desde un hilo del kernel con dirección de kernel. Si falla, cuenta
  `sem-import-failed` y el flip cae a "esperar en CPU antes de pedirlo" (sin espera dentro del frame; el work loop vuelve a
  mirar con el timer de 1 ms).
- **Deduplicación [DC].** Desde 8143135 el RM de NVGA da el mismo sem_ref a la misma memoria con el mismo índice
  (`NV0000_CTRL_CMD_CLIENT_OBJECTS_ARE_DUPLICATES`), con recuento. La capa de presentación cuenta referencias por
  timeline (`struct nvga_pres_sem.refs`) y solo libera el import de NVKMS con la última. Resultado: un import por timeline
  de escritor que dura mientras viva alguien que lo tenga, no uno por frame.

## 6. El display pipe

`NVGAccelerator::newDisplayPipe` crea un `NVGADisplayPipe` (subclase de `IOAccelLegacyDisplayPipe`: el init del pipe
legado exige `IOAccelLegacyDisplayMachine` o hace pánico [C], y NVGA ya la tiene). Vtable: 318 ranuras, las 310 de la
familia más destructor, metaclase y 5 de NVGA (`check_vtable_obj.py` PASS).

**[C] de la familia:** `performTransaction` corre en el work loop del pipe sin el lock de la familia; la base devuelve
0xe00002c7; NotReady (0xe00002d8) se reintenta; `validateTransaction` base devuelve 0; `isTransactionComplete` base compara
`txn+0x54`; `getPlaneIOSurface(plane, j)` es prestado; `getPlaneSrcRect` devuelve floats en xmm y no se usa (el kext no
lleva SSE).

**Contrato de NVGA:**

- `performTransaction`: si no está armado o la pantalla no es de NVGFB, la base. Si no: IOSurface del plano 0,
  `fam_lock`, `nvga_present_submit` (vía `ps_queue`), registro con el `t_commit` más nuevo. Cola llena o `LIMIT` →
  NotReady; rechazo (formato, tamaño, no scan-out) → Unsupported. Los rects se ignoran [P]: v1 es pantalla completa.
- `isTransactionComplete`: responde desde los registros (completada cuando su flip llegó a pantalla o fue reemplazado);
  sin registro, la base.
- `signalTransactionInterrupt` de la base: el work loop la llama por pipe al completar.

**Pipe activo (0.6.16, K1 12-11).** `transactionEnd` responde NotReady antes de `performTransaction` si el pipe no está
activo (+0x298), y solo lo activa `init_framebuffer_resource` cuando `initFramebufferResource` (ranura 267) entrega
memoria de vídeo que la familia puede cablear y mapear. La base no entrega ninguna: con el compositor de GPU la pantalla
quedaba en negro. NVGA entrega un `NVGAVidMemory` marcado `fbres` (como el `NVDisplayPipe` de la referencia): `allocPhysical` y
`commitIntoGPUPageTable` aceptan sin respaldar nada, porque ningún trabajo de GPU pasa por las tablas de la familia
(A3m §4). `nvga-present` publica `pipe-active`, `pipe-wsaa-deferred` y `pipe-last-refusal`.

## 7. Armado

`setProperties {"nvga-present": true|false}`, solo root. Al armar se publica `IOAccelDisplayPipeCapabilities
{DisplayPipeSupported, TransactionsSupported}` y `nvga-present-armed`; al desarmar se retiran. WindowServer solo lo lee al
arrancar: después de armar hace falta cerrar sesión y volver a entrar [P]. Al parar (`stop`), NVGA pide un flip a home
(el buffer propio de NVGFB), espera ≤100 ms, desmonta el work loop y, tras `a4_stop`, hace forget y libera lo que quede.

**Armado persistente (P8).** `sudo nvga_ctl present on|off` arma o desarma y lo deja así: el armado es estado del
kernel y no depende del proceso que lo pidió; solo `off` o `present_stop` lo quitan. `nvga_ctl flip` no desarma lo que
encontró armado. ioreg: `armed`, `armed-by` ("nombre (pid n)" del último cambio, "stop (kernel)" tras parar), `arms`,
`disarms`.

## 8. Claves de ioreg

`nvga-present` (diccionario, cada ≥500 ms): `bind-status`, `head-ok`, `pitch-align`, `formats`, `pool-made`,
`pool-failed`, `pool-dropped`, `pool-misses`, `scan-allocs`, `scan-alloc-failed`, `plain-allocs`, `nvgfb-flips`,
`nvgfb-flip-refused`, `nvgfb-last-flip-status`, `nvgfb-dones`, `nvgfb-homes`, `nvgfb-forgets`, `nvgfb-forget-busy`,
`forget-retried`, `forget-waits`, `done-ok`, `done-abandoned`, `flip-waits`, `flip-wait-not-ready`, `flip-not-scanout`,
`flip-wrong-size`, `rgb10a2-fourcc`, `scanout-fourccs` (las FourCC que la cabeza saca ahora), `wl-gen-sleeps`,
`wl-gen-wakes`, `sem-imports`, `sem-import-failed`, `kapi-imports`, `kapi-import-failed`, `pipe-transactions`,
`pipe-base`, `pipe-refused`, `swap-presented`, `swap-refused`, `root-submits`, `wl-kicks`, `wl-passes`, `wl-timer`.
Por cabeza, `PRESENT_STATS` da las estadísticas del núcleo.

## 9. `nvga_ctl flip [frames] [BGRA|RGhA|rgb10a2:XXXX]` (root, 240 por defecto, BGRA por defecto)

`RGhA` pinta en media precisión; `rgb10a2:XXXX` nombra XXXX como FourCC de RGB10A2 (se queda tras la prueba) y pinta
con rojo en los bits bajos. Un formato que la cabeza no ofrece se para en el paso 2.

Sin WindowServer ni Metal:

1. arma y espera en ioreg `device`, `head-ok` y `pool-made`;
2. crea dos IOSurfaces BGRA del modo exacto, `bytes_per_row` alineado a `pitch-align`, gris con un cuadro blanco a la
   izquierda o a la derecha; GRANT; espera `scan-allocs` +2;
3. alterna los dos frames: exige completadas == frames, sin rechazos, sin `pool-misses` ni abandonados;
4. 30 frames con hold sobre el semáforo del propio proceso (el de `cpulock`), con SET_VALUE 2 ms después del submit;
   `flip-waits` e importaciones se informan (INFO), no se exigen, hasta ver la importación desde hilo del kernel;
5. flip a home (superficie 0): `nvgfb-homes` +1;
6. cierra y suelta: `nvgfb-forgets` +2;
7. desarma si fue él quien armó.

En pantalla se ve el cuadro saltar de lado a lado a la frecuencia del modo; sin tearing debe verse limpio.

## 10. Abierto

- [H] `importSemaphoreSurface` de KAPI desde hilo del kernel con dirección de kernel.
- [P] si la familia crea pipes para los IOFramebuffer de NVGFB (si no, la ruta queda en `nvga_ctl flip` y el sumidero A6).
- [P] qué recurso (a o b) debe presentar el sumidero del swap legado (A6).
- [P] FourCC de IOSurface para RGB10A2 (§3).
- [P] rects: v1 ignora src/dst rect.
- [P] planos creados antes de que el pool esté listo usan memoria normal (`flip-not-scanout`).
- [P] WindowServer necesita cerrar sesión tras armar.

## 11. Secuencia K1

Necesita NVGDisplay y NVGFramebuffer de `claude/nvgfb-export2` (sobre `claude/nvgfb-k1-14`), y NVGA de esta rama compilado
con `kext/build_kext.sh` en el Mac (la unidad `nvga_present.cpp` necesita las cabeceras NV de ogkm, ya en el script). La
instalación en el auxKC solo con sudo de Isaac, a través del coordinador.

1. compilar NVGA en el Mac; `tools/check_kpi.py` y `check_vtable_obj.py` deben pasar;
2. `sudo kext/install_auxkc.sh check` y luego `install` (Isaac);
3. arrancar el stick K1 con `nvga=1 nvgaccel=1 nvgfb=1` (más los boot-args K1 habituales, `-v`);
4. `ioreg -l | grep -A3 nvga-present` (sin sudo): `bind-status` 0 y `head-ok`;
5. `sudo nvga_ctl flip` (Isaac): PASS y el cuadro alternando sin cortes; guardar la salida y `ioreg` antes y después;
6. si 5 pasa: `sudo nvga_ctl flip 2000` para medir pérdidas a lo largo;
7. WindowServer por el pipe (F4): `sudo nvga_ctl present on`, comprobar `armed-by` en ioreg, cerrar sesión y volver a
   entrar, y mirar `pipe-transactions` y `nvgfb-flips` (si WindowServer usa NVGADisplayPipe); `sudo nvga_ctl present off`
   y otro cierre de sesión lo devuelven.

Desde el 15.º K1, el paso 5 puede ir dentro de `sudo nvga_ctl all` (flip es la última etapa, con `--frames 240` por
defecto, porque quita la pantalla a WindowServer unos segundos); si una etapa anterior deja un Xid, flip no corre. El
paso 6 sigue aparte (`sudo nvga_ctl flip 2000`). La ruta de flip contra el núcleo (scan-out por `vram_alloc_plane`,
`nvga_present_submit`, holds liberados por el semáforo, vuelta con superficie 0 y memoria olvidada al soltar las
IOSurfaces) se prueba en el host con `host/ctl/run_ctl_host.sh`, con una pantalla falsa que engancha un flip cada 4 ms.

Nota: el mensaje de un commit anterior decía "156/156" para el núcleo; era una errata, el núcleo da 160/160.
