# ukc: capa de compatibilidad Linux propia para `nvidia-uvm` dentro de NVGRM (K-UVM, tramos U0 y U1)

ukc deja compilar y ejecutar el `nvidia-uvm` NVIDIA del tag seleccionado (620.85.02 como objetivo actual; 620.70.06 como baseline anterior, MIT, `kernel-open/nvidia-uvm`, **sin modificar**) y su
`kernel-open/nvidia/nv_uvm_interface.c` (MIT, sin modificar) dentro del kext NVGRM, sobre la misma KPI que usa la capa
XNU del RM (`kernel/xnu/include/nvxnu_kpi.h`). Está escrita desde cero a partir del comportamiento documentado de la
API del núcleo Linux. No lleva código GPL ni nada del `lkc` de la referencia. Licencia GPL-3.0-only.

Plan y decisiones: `2508c38b:docs/historico/diseno/K-UVM-nvgrm.md` (opción A, §4 y §8).

## API incorporada para 620.85.02

El archivo NVIDIA `uvm_perf_dynamic_threshold.c` de 620.85.02 necesita `div64_u64`, que no consumían las fuentes del tag anterior. ukc proporciona esta operación en `include/ukc/math64.h` usando división unsigned de 64 bits nativa x86_64; el llamador garantiza divisor no cero. `host/test_ukc.c` prueba cocientes de rango completo, incluidos valores con el bit alto activo.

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
  Una petición con `__GFP_NORETRY` de más de 64 KiB falla sin preguntar a XNU, que para contestar recorrería toda la
  memoria del Mac (0,4-0,5 s con 32 GB): `nvidia-uvm` pide así los 2 MiB de cada bloque y sigue con trozos de 64 KiB.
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
etiqueta 620.85.02 (commit NVIDIA fijado en `driver_versions.py`).

## U2: dentro de NVGRM

`kernel/uvm/glue/nvxnu_uvm_glue.c` es el backend que NVGRM enlaza con `kernel/k1/build_kext.sh ... --uvm`, en lugar
de `kernel/xnu/src/nvxnu_uvm_absent.c`. Hace estas cosas:

- arranca ukc alrededor de `nv_uvm_init`;
- hace de `uvm_init`/`uvm_exit`;
- da `nvidia_dev_get_pci_info`, que envuelve el IOPCIDevice de la GPU;
- lleva las llamadas de `XnuNvgUVM` a las `file_operations` de `nvidia-uvm` en el hilo del proceso.

Lo demás de U2 está en `kernel/xnu`: `nvidia_dev_*`, la ISR, `nv_schedule_uvm_*` y las `ukc_kpi_*` de XNU. Los
detalles están en el §9 del plan. `u2-symbols.txt` sigue siendo la lista de lo que la puerta deja para el enlace.
`kernel/uvm/check_u2_link.sh` comprueba en la nube que el enlace completo no deja nada sin resolver.

## Parámetros del módulo (K-UVM §10)

Los `module_param` de nvidia-uvm se leen de boot-args como Linux los lee de su línea de comandos:
`nvidia_uvm.<nombre>=<valor>` (por ejemplo `nvidia_uvm.uvm_debug_prints=1`). `module_param` deja un registro
`ukc_param__<nombre>`; `build_uvm_ukc.sh` genera la tabla (`OUT/gen/ukc_params_table.c`) y `module_init` la aplica con
`ukc_params_apply` (`src/ukc_params.c`) antes de `uvm_init`. Sin el boot-arg, cada parámetro queda con su valor por
defecto. Los mensajes de ukc y nvidia-uvm (`printk`) quedan, además, en el anillo `xnvg-log` de XnuNvgRM
(`kernel/uvm/u4/uvmlog.sh`).
