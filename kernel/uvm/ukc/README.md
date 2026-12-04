# ukc: capa de compatibilidad Linux propia para `nvidia-uvm` dentro de NVGRM (K-UVM, tramos U0 y U1)

ukc deja compilar y ejecutar el `nvidia-uvm` 620.70.06 de NVIDIA (MIT, `kernel-open/nvidia-uvm`, **sin modificar**) y su
`kernel-open/nvidia/nv_uvm_interface.c` (MIT, sin modificar) dentro del kext NVGRM, sobre la misma KPI que usa la capa
XNU del RM (`kernel/xnu/include/nvxnu_kpi.h`). Está escrita desde cero a partir del comportamiento documentado de la
API del núcleo Linux. No lleva código GPL ni nada del `lkc` de NullMoth. Licencia Apache-2.0.

Plan y decisiones: `kernel/docs/K-UVM-nvgrm.md` (opción A, §4 y §8).

## Qué hay

| Ruta | Qué es |
|---|---|
| `include/ukc/*.h` | la API Linux que ve `nvidia-uvm`, por familias (tipos, atómicos, bits, cerrojos, tareas, tiempo, memoria, páginas, colas, árboles, ficheros, DMA, PCI, procfs) |
| `include/linux`, `asm`, … | unas 160 cabeceras de una línea que incluyen `<ukc/all.h>`: el código de NVIDIA incluye cabeceras Linux libremente |
| `include/conftest/ukc_answers.h` | las respuestas de conftest, a mano: forma de la API de Linux 6.8; lo que XNU no tiene (HMM, NUMA, mmu_notifier, dma-buf, SVA) responde como un Linux compilado sin ello |
| `src/*.c` | las implementaciones (17 ficheros) sobre `nvxnu_kpi.h` |
| `host/` | pruebas en el host con ASan y UBSan sobre el sustituto pthread de la KPI |
| `build_uvm_ukc.sh` | la puerta de U1 (abajo) |
| `u2-symbols.txt` | lo único que puede quedar sin definir al enlazar, y quién lo pone |

## Cómo se comporta (lo que no es obvio)

- **Cerrojos.** `spinlock_t` y `rwlock_t` son de ukc: una palabra atómica con las interrupciones de la CPU desactivadas,
  como Linux. Todo lo que duerme (mutex, rwsem, semáforos, colas de espera, completions, bits) aparca en una tabla de
  128 cerrojos spin de la KPI indexada por dirección, con el protocolo de estados de Linux (`set_current_state` y
  `schedule`).
- **Tareas.** `current` es una `task_struct` por hilo XNU. El user client enlaza la tarea al `mm_struct` del proceso
  durante cada llamada (`ukc_task_enter_user`/`exit_user`). Los kthreads tienen `mm == NULL` y `PF_KTHREAD`.
  `copy_from_user` desde un hilo sin proceso falla (devuelve todo como no copiado y rellena con ceros). No cae en la
  memoria del núcleo.
- **Memoria.** `kmalloc` usa el heap de la KPI. Las peticiones que no bloquean en contexto atómico salen de una reserva
  de bloques de 4 KiB. `alloc_pages(order)` es una sola asignación contigua alineada a su tamaño, con un `struct page`
  por página. `virt_to_page`, `pfn_to_page` y `vmalloc_to_page` responden desde dos árboles rojo-negro de las
  asignaciones vivas, y dan NULL para la memoria que no salió de ukc. En contexto atómico no se crea memoria cableada:
  la petición falla, como un `GFP_ATOMIC` agotado. El último `put_page` en contexto atómico libera desde un work item.
- **DMA.** Solo mapea un `struct device` que envuelve el dispositivo de NVGRM (`ukc_pci_dev_wrap`), a través de
  `nvxnu_kpi_dma_map`. Es la misma vista IOMMU/DART que usa el RM. Un mapeo es un solo tramo de bus contiguo: si el
  mapeador no lo da, o queda fuera de la máscara DMA, devuelve `DMA_MAPPING_ERROR`. `dma_to_phys` responde desde la
  tabla de mapeos vivos.
- **Temporizadores.** Una lista propia y un hilo de ukc, como la rueda de Linux. Armar y borrar funciona en cualquier
  contexto, sin recursos por temporizador. Los callbacks corren dentro de una sección atómica, como el softirq.
- **Ficheros.** `/dev/nvidia-uvm` es el user client `XnuNvgUVM` (U3). Cada conexión es un `struct file` que se entrega
  a las `file_operations` de `nvidia-uvm`. El descriptor que da `SET_FD` se registra con el proceso, y así `fget(fd)`
  lo encuentra como en Linux. Cerrar la conexión es cerrar el descriptor.
- **Sin VMAs.** ukc no conoce las VMAs del proceso hasta que exista `mmap` de `/dev/nvidia-uvm` (tramo posterior a
  U5). Por eso `find_vma` no encuentra nada, `get/pin_user_pages` dan `-EFAULT` y `handle_mm_fault` da SIGBUS. Es lo
  que responde Linux para un rango sin VMA.
- **procfs.** Es un árbol real en memoria, sin montar. `ukc_proc_read` lo lee para diagnóstico. Borrar una entrada
  espera a que termine una lectura en curso.
- **D-K23.** ukc no define ningún global que también defina el núcleo: las funciones de tipo libc, `msleep` (que la
  KPI BSD exporta) y similares llevan nombre `ukc_` detrás de una macro.

## Puerta y pruebas

```sh
# puerta U1: nvidia-uvm (118 fuentes con nv_uvm_interface.c) + ukc como objetos x86_64 de kernel macOS,
# comprobación de enlace y de D-K23 (en la nube o en el Mac; no hace falta GPU)
kernel/uvm/ukc/build_uvm_ukc.sh OGKM_TREE OUT_DIR [JOBS]
#   opcional: XNU_EXPORTS=fichero con los nombres que exporta el kernel (sin el '_') para la comprobación D-K23

# pruebas de ukc en el host, con ASan y UBSan (sin árbol de NVIDIA)
kernel/uvm/ukc/host/run_ukc_host.sh [OUT_DIR]
```

Ambas corren en `.github/workflows/host-tests.yml`. Del árbol de NVIDIA la puerta solo baja `kernel-open` de la
etiqueta 620.70.06.

## Lo que falta (tramo U2, lado NVGRM)

`u2-symbols.txt` enumera lo que tiene que poner U2: las `ukc_kpi_*` en el lado XNU (señal pendiente, `on_each_cpu`,
`yield`, ranura de `preempt_disable` por CPU), las `rm_gpu_ops_*` del RM, y lo que `nv.c` da a `nv_uvm_interface.c` en
Linux (`nvidia_dev_*`, `nvidia_stack_t_cache`, `rm_is_altstack_in_use`, `nv_ats_supported`, `os_cc_enabled`,
`NVreg_EnableNUMA`). Más el ISR, `nv_uvm_init`/`exit` y los tres `nv_schedule_uvm_*` (§7 del plan).
