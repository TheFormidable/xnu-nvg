# K0c. El RM de NVIDIA compilado como código de kernel de macOS

> **Nota (22-dic-2026):** Documento de diseño de principios de diciembre: explica por qué está hecho así, pero sus frases sobre lo que falta o no se ha probado ya no valen. El estado actual está en el [README](../../README.md) y lo que falta en [PENDIENTES](../../docs/PENDIENTES.md).

**Parte de:** [K0-estudio-port.md](K0-estudio-port.md) · **Fecha:** 2026-12-04 · **Estado:** solo compilación. No se ha enlazado ningún kext ni se ha cargado nada.

## Resultado

**El RM entero de open-gpu-kernel-modules 620.70.06 (`src/nvidia` + las partes de `src/common` que enlaza) compila como código de kernel x86_64 de macOS sin cambiar una línea:**
- 1121 de 1121 ficheros, 0 errores;
- un minuto con 4 núcleos.

`kernel/k0c/build_rm_macho.sh` toma las líneas de compilación del propio `make` de NVIDIA, conserva todos sus defines e includes y solo cambia la cadena de herramientas:
- `clang -target x86_64-apple-macos13 -mkernel`, que en el Mac es `xcrun clang -arch x86_64`;
- quita los flags de GCC/Linux: `-mcmodel=kernel`, retpolines y `-fcf-protection`;
- añade `-DNV_UNIX`. `cpuopsys.h` lo deriva de `__unix__`, que los targets de Apple no definen. Es el lado "unix" del RM (`arch/nvalloc/unix`), el mismo en el que se apoyan Linux y FreeBSD, y donde se enchufa la capa XNU.

## Lo que el RM Mach-O pide al sistema

Son **426 símbolos** (`kernel/inventory/ogkm-620.70.06-rm-undefined-macho.txt`), los mismos 438 de la compilación Linux con dos diferencias:
- **sin** los 13 `__x86_indirect_thunk_*`: eran flags de Linux, no necesidades del RM;
- **con** `__bzero`, que el compilador emite para Mach-O y el kernel de macOS ya exporta.

Con esto, la lista de trabajo de [K0b §6](K0b-especificacion-comportamiento.md) queda confirmada para macOS: 221 por implementar, 122 stubs honestos (70 + 52 de fabric), 71 de criptografía SPDM, 4 constantes y 7 por revisar.

## D-K16. El RM se compila con la interfaz unix de Linux

**Lo que pasó en el Mac.** La primera repetición en el Mac (`xcrun clang`, SDK 26.5, 4 de diciembre) compiló 1110 de 1121 ficheros.

Los 11 fallos venían de cómo deriva el sistema el `make` de NVIDIA, no del código:
- `utils.mk` toma `TARGET_OS` de `uname`, y solo con `Linux` añade `-DNV_LINUX`.
- En Darwin no hay define de sistema, y `nvUnixVersion.h` se niega a compilar sin `NV_VERSION_STRING`. Eso rompió 10 ficheros.
- `g_nvid_string.c` lo escribe una regla de `make`, no una línea de compilación, así que `make -n` no lo crea. Eso rompió el fichero 11.

En la nube no había salido porque el `make` de Linux añade `-DNV_LINUX` y el fichero ya existía de un `make` completo anterior.

**Decisión.** El script pasa `TARGET_OS=Linux TARGET_ARCH=x86_64` a `make -n` y escribe `g_nvid_string.c` cuando falta. El fichero tiene las mismas dos definiciones (`NVRM_ID`, `pNVRM_ID`) con la versión de `version.mk`.

Así el resultado ya no depende de la máquina:
- verificado en la nube desde un `_out` limpio, da 1121 de 1121 y los mismos 426 símbolos, byte a byte;
- no se modifica ningún fuente de NVIDIA.

**Por qué esta interfaz.** El RM tiene una sola interfaz con el sistema operativo para los unix (`arch/nvalloc/unix`), y `NV_LINUX` solo activa piezas de ella. Usarla tal cual es más honesto que inventar una variante Darwin que NVIDIA no mantiene.

**Coste.** Los 19 símbolos que solo existen con `NV_LINUX` se implementan como stubs honestos: devuelven error o «no disponible» y nunca fingen éxito.
- `os_cgroup_*` y `os_dmem_cgroup_*`;
- `os_is_tdisp_tdi_run_state` y `os_map_device_paddr_range_protected`;
- los `nvlink_*Lock`;
- `nv_uvm_suspend` y `nv_uvm_resume`.

Todos son cgroups, TDISP, NVLink o suspensión de UVM, nada de eso hace falta para una dGPU de escritorio en XNU. Ya están en la cuenta de stubs de K0b §6.

## Lo que ya confirmó el Mac

- **De los símbolos que pide el RM, los KPI de XNU solo dan `__bzero`.** Los otros 425 (`os_*`, `nv_*`, `libspdm_*`...) los escribe la capa XNU. El RM no pide ni `memcpy` ni `strlen`: usa siempre su propia capa de sistema, como en Linux.
- **D-K12 es viable.** `ml_at_interrupt_context`, `ml_get_interrupts_enabled` y `ml_set_interrupts_enabled` están en `com.apple.kpi.libkern`.

## Repetición en el Mac con el script corregido

El 4 de diciembre (`xcrun clang`, SDK 26.5, 4 núcleos, 1 min 40 s) el resultado fue:
- 1121 de 1121 ficheros, 0 fallos y 0 errores;
- `ld -r` produce un único objeto `nv-kernel-macho.o` (Mach-O x86_64 `MH_OBJECT`, 18 MB);
- los 426 símbolos indefinidos son idénticos byte a byte a los de la nube.

K0c queda cerrado. El siguiente paso de K0 es escribir la capa XNU contra esos 426 símbolos, solo compilación.

Nada de esto carga el kext. K1 (carga en una entrada de arranque aparte) sigue sin estar autorizado.
