# A1: page-off sin el cerrojo de la familia

> **Nota (22-dic-2026):** Implementado en NVGA 0.6.50 y apagado por defecto (`nvgapounlocked=1`). Falta validarlo en un arranque. El estado actual está en el [README](../README.md) y lo que falta en [PENDIENTES](PENDIENTES.md).

Fila A1 de docs/AUDITORIA-REFERENCIA.md. La referencia (3.0.20, `nvPoCopyUnlocked`) copia la VRAM a memoria de sistema
(page-off, una lectura de CPU: captura de pantalla, Firefox, OBS, Zoom) sin el cerrojo del acelerador, así WindowServer
no espera a la copia. NVGA la hace con `fam_lock` tomado (`pageoff_plane`, kext/nvga_cache.cpp); solo suelta el cerrojo
mientras espera los holds.

## Por qué no basta con soltar el cerrojo alrededor de la copia

El backend del RM (rm/nvga_rm.c, rm/nvga_ce.c) supone que todas sus entradas están serializadas por el cerrojo de la
familia (cabecera de nvga_ce.c). Si la copia corre sin él, compite con:
- el canal del copy engine (pushbuffer, GPFIFO y búferes de paso compartidos entre copias);
- las ventanas BAR1 (`bar1_window`) que usan el camino BAR1, los blits de WindowServer (nvga_wsurf.cpp) y la presentación;
- la tabla `mem` (vram_free de otro plano) y `rm->last_status`.

## Diseño

1. **Cerrojo propio del RM de NVGA** (`IOLock`, en el kext): lo toma cada entrada del backend y de nvga_present/wsurf
   que toque el RM. Orden fijo: familia → RM. Con la familia tomada no cambia nada, solo se añade el segundo cerrojo.
2. **Page-off en dos fases en el núcleo** (src/nvga_core.c, probado en host):
   - `nvga_pageoff_begin` (con la familia): comprobaciones de `pageoff()`, `kernel_pins++` (no se desaloja ni se libera),
     `po_inflight` en el plano, y una foto de bloque, generación y descripción.
   - copia (sin la familia, con el cerrojo del RM): `be->copy`/`copy_rows` con la foto.
   - `nvga_pageoff_end` (con la familia): `kernel_pins--`; marca `VALID_SYS` solo si el bloque y la generación no
     cambiaron y no hay escritor pendiente; si no, BUSY y se repite (máx. 4 rondas, como ahora).
   - Mientras `po_inflight`: otro page-off espera (el mismo `nvga_po_decide`), una escritura de CPU (cpu_lock de escritura)
     espera, y `ensure_vram`/page-on no toca ese plano.
3. **Solo sin cerrojo cuando se puede soltar** (`nvga_owner_may_release`, como la espera de holds); con la familia
   fijada por NVGA (pin) se copia con ella tomada, como hoy.
4. Interruptor: boot-arg `nvgapounlocked=0` vuelve a la copia con el cerrojo.

## Prueba

- Host: test_nvga_core (begin/end: escritura a mitad de copia → BUSY y repetición; desalojo/borrado bloqueados por el pin).
- K1: `tools/tanda/38-acc-captura.sh` antes y después (page-offs fallidos 0, copia más larga; con A1 WindowServer no debe
  pararse durante una captura), sin Xid, y una sesión larga con capturas mientras se mueven ventanas.

Necesita reinicio (kext). Riesgo: pánico del kernel si queda una entrada del RM sin el cerrojo nuevo; por eso el
interruptor y la prueba larga antes de dejarlo encendido por defecto.
