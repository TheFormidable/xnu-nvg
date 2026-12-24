# RAM prestada a la GPU: auditoría del 24-dic (corrupción del 23-dic 21:27)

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
1. `nvga_surf.cpp` a4_drop_stale y a4_sweep: con el canal de copia colgado, `host_free` deja las páginas fijadas, pero el
   kext suelta el descriptor y, al morir la IOSurface, se desfijan. Requiere «channel taken for hung» en el registro
   (no visto).
2. `kernel/uvm/ukc/src/ukc_file.c` vma_close llama a `close` antes de quitar las páginas (Linux al revés). Las páginas
   tienen referencia.
3. `nvxnu_kpi_dma_map` ignora `read_only`: sin IOMMU no hay protección de bus (igual que Linux sin IOMMU); protege la
   PTE de la GPU.

No revisado: el orden interno del RM/GSP al destruir canales (código de NVIDIA), ni `NVGAControl.cpp` (herramienta manual).
Sin revisión independiente.

## Cómo detectarlo
1. Memoria física primero: diagnóstico de RAM (Windows `mdsched`, mejor MemTest86 varias pasadas).
2. `python3 tools/ramguard/ramguard.py` en el Mac, con alguien delante: mata procesos que fijan RAM mientras la GPU
   escribe y vigila la RAM que queda libre. `FAIL` demuestra una escritura ajena; `PASS` no la descarta.
