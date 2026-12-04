# K0c. El RM de NVIDIA compilado como código de kernel de macOS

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

## Qué falta de K0c (Mac, solo compilación)

1. Repetir el script con `xcrun clang` del SDK 26.5 y `ld -r` para obtener un único objeto, y comprobar que el resultado coincide.
2. Cruzar los 426 símbolos con lo que exporta el kernel de macOS (`Kernel.framework`, los símbolos de `com.apple.kpi.*`), para separar lo que XNU ya da (`__bzero`, `memcpy`, `strlen`...) de lo que tiene que escribir la capa.
3. Confirmar que `ml_at_interrupt_context` y `ml_get_interrupts_enabled` son KPI, como pide D-K12.

Nada de esto carga el kext. K1 (carga en una entrada de arranque aparte) sigue sin estar autorizado.
