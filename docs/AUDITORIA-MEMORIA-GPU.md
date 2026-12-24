# RAM prestada a la GPU: auditoría del 24-dic (corrupción del 23-dic 21:27)

> **CAUSA ENCONTRADA (24-dic, 14:39): no es el driver ni la RAM.** Es RestrictEvents 1.1.7, el kext que cambia el nombre
> de la CPU en «Acerca de este Mac». Escribe «AMD Ryzen 5 5500» sobre «Intel Core i…» en la página de la caché de
> librerías que macOS ya tiene en RAM (`dyld_shared_cache_x86_64h` +0xe5bc000, bytes 0xb1d a 0xb2d).
> - **Prueba:** `vigilar.sh` guardó el bloque en otro arranque y su suma es `ec89cb15…d8634`, la misma del 23-dic. El bloque
>   del disco da la buena, y solo difieren esos 16 bytes. En su código, `csValidatePage` cambia la página tras validarla.
> - **Por qué salía tras cargar modelos:** la carga llena la RAM y macOS expulsa las páginas vecinas. Al releerlas suma el
>   bloque entero con la parte cambiada, falla (error 94) y cierra la app que la pidió, como Brave y Terminal.
> - **Arreglo:** `revcpu=0` en los boot-args. «Acerca de» deja de decir Ryzen; nada más cambia. Sin validar todavía.
> - **18-dic:** mismo error 94 en `system_profiler`, que lee ese nombre. Encaja, pero ya no hay registro para comprobarlo.
>
> Lo de abajo es la búsqueda anterior a encontrarla.

Lectura de código, sin GPU. **Ningún hueco demostrado que explique lo de las 21:22.** Tampoco descarta el driver.

## Revisado
| Camino | Orden de liberación | Resultado |
|---|---|---|
| Fijado de RAM de usuario (CUDA) `kernel/xnu/src/nvxnu_vm.c` os_lock/unlock_user_pages | RM de NVIDIA: PTE y TLB, deshace DMA, unwire | sin hueco |
| Mapeo DMA lineal (8e806771, activo en ese arranque) `kpi/nvxnu_kpi_iokit.cpp`, `include/nvxnu_dma_fill.h` | páginas por segmento | direcciones correctas; `host/test_dma_fill.c` |
| Mapeos de sysmem en procesos `src/nvxnu_rmt.c` map_get | referencia a la asignación hasta desmapear | sin hueco |
| UVM `kernel/uvm/ukc` | páginas con referencia; DMA sin IOMMU | sin hueco que libere antes de tiempo |
| IOSurface en el copy engine `accel/rm/nvga_ce.c`, `kext/nvga_surf.cpp` | espera a la GPU, desmapea, libera | un caso borde (1) |
| NVGFB, audio HDMI | no prestan RAM (NMHDA apagado) | |

## Desviaciones encontradas (ninguna explica el caso)
1. H1, cerrada: con el canal de copia colgado, el kext soltaba el descriptor y XNU desfijaba las páginas
   (`nvga_surf.cpp`, a4_drop_stale y a4_sweep). Ahora se retiene (`host_keep`) y se anota. En el registro del arranque del
   daño no hubo ningún canal colgado.
2. H2, cerrada: los mapeos de kernel hechos desde páginas físicas no contaban en `kmaps` (`nvxnu_vm.c`). Ahora todos
   retienen las páginas; si el RM suelta páginas de usuario aún mapeadas, se quedan fijadas y se anota.
3. `kernel/uvm/ukc/src/ukc_file.c` vma_close llama a `close` antes de quitar las páginas (Linux al revés). Las páginas
   tienen referencia. Las de los semáforos (`vm_insert_page` con `building`) no la tenían y ahora sí, como en Linux; solo
   importaba si un hilo libera el semáforo mientras otro lo mapea, y no se ha visto. No validado físicamente.
4. `nvxnu_kpi_dma_map` ignora `read_only`: sin IOMMU no hay protección de bus (igual que Linux); protege la PTE de la GPU.

## Páginas de solo lectura
XNU no rebaja en silencio un `prepare` de escritura a solo lectura: o falla o la memoria es escribible
(`IOGeneralMemoryDescriptor::wireVirtual`). Por eso las ~21k «not wired for writing» y las «prepared read only» son
rechazos, y esas copias van por el búfer intermedio. El RM marca de solo lectura en la GPU lo que fija sin escritura.

No revisado: el orden interno del RM/GSP al destruir canales, ni `NVGAControl.cpp` (herramienta manual).

## Cómo detectarlo
Memoria física primero: diagnóstico de RAM (Windows `mdsched`, mejor MemTest86 varias pasadas). `tools/ramguard` no se
lanza en el Mac (no es seguro según la segunda lectura, y un `PASS` no exculpa).

## Tercera lectura (24-dic, tarde): qué dicen las sumas del registro
- Los 100 avisos (21:27:23 a 21:42:49) son **un solo bloque** (`dyld_shared_cache_x86_64h` +240893952, 16 KiB) con la
  **misma** suma mala: algo cambió una vez y se quedó, no hay nada que siguiera escribiendo.
- `tools/ramhash/ramhash`, pasado en el Mac con el bloque bueno del disco: no fue un bit, ni dos bits de una palabra, ni un
  tramo a ceros o a unos, ni la copia de otro tramo del bloque, ni un contador menor de 1024.
- La hora del aviso no es la del daño. macOS solo vuelve a sumar el bloque al releer una parte expulsada, así que el daño
  pudo ocurrir en cualquier momento desde el arranque y la carga grande solo destaparlo (deducción).
- (Superado, ver arriba) Seguían abiertas tres causas: una escritura perdida (GPU o núcleo), un módulo de RAM (no tiene ECC) o una lectura mala del
  USB guardada en caché.
- Revisado además, sin hueco: `prepare` a medias y `complete` en XNU (`IOMemoryDescriptor.cpp`), cierre de RMT y UVM con
  llamadas en curso, y PA4: registro por plano, desmapeo antes de soltar y olvido al reusar un id de superficie.
- En reinicio25, a 1 h 40 min del arranque, tras 9,9 GB de carga y la tanda CUDA: 1.206.456 páginas (4,6 GiB) en RAM
  comprobadas contra la firma de Apple, **0 malas**.

`tools/ramhash/vigilar.sh` repite esa comprobación cada 2 minutos mientras se prueba otra cosa. Si algo daña una página, dice
entre qué dos momentos y la guarda: su contenido dirá quién escribió. Solo lee y no usa la tarjeta.
