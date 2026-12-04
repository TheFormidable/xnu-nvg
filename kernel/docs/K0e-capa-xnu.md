# K0e. La capa XNU del RM de NVIDIA

**Parte de:** [K0-estudio-port.md](K0-estudio-port.md) · **Fecha:** 2026-12-04 · **Estado:** solo compilación. No se ha enlazado ningún kext ni se ha cargado nada; K1 sigue sin estar autorizado.

K0c dejó el RM compilado como Mach-O de kernel, pidiendo 426 símbolos al sistema ([K0c-rm-macho.md](K0c-rm-macho.md)). K0e escribe la capa que los da. Este documento crece con cada tramo.

## Progreso

| tramo | símbolos | estado |
|---|---|---|
| declaraciones exactas | 425 de 426 (`__bzero` lo emite el compilador y lo da XNU) | hecho |
| stubs honestos, generados | 159: 69 stub, 19 fabric, 71 cripto | hecho, compilan con `-Werror` contra las cabeceras de NVIDIA |
| utilidades de NVLink/NVSwitch | 33 | pendiente |
| núcleo: memoria, cadenas, locks, tiempo, registro, CPU | ~95 | pendiente |
| dispositivo: PCI, DMA, mapeos, IRQ, ACPI, energía | ~130 | pendiente |

Medido con `kernel/xnu/build_layer.sh`: de los 426, la capa ya define 159 y faltan 267. La capa necesita una sola cosa de fuera, `nvxnu_stub_hit`.

## Declaraciones exactas

`kernel/inventory/gen_rm_prototypes.py` busca, para cada símbolo, una unidad del RM que lo usa (`llvm-nm -u` sobre los objetos de K0c). Después analiza esa unidad con libclang y sus mismos flags de K0c, y anota la declaración que el RM ve: tipo, retorno, parámetros, si es variádica y la cabecera.

El resultado está en `kernel/inventory/ogkm-620.70.06-rm-prototypes.csv`. Si una cabecera no se analiza bien, el script se detiene, porque libclang convierte en silencio un tipo desconocido en `int`.

## Stubs honestos

`kernel/xnu/gen_stubs.py` genera `kernel/xnu/gen/nvxnu_stubs_{os,crypto,nvswitch,nvlink}.c`. Cada fichero incluye las cabeceras de NVIDIA que declaran sus funciones, así que el compilador comprueba cada stub contra el prototipo de NVIDIA.

El valor de cada stub sale, por este orden, de:
1. **Una entrada explícita en `POLICY`, con su origen.** Puede ser lo que devuelve Linux en una dGPU de escritorio sin esa función, o el fallback que el propio `os-interface.h` de NVIDIA define para los unix que no son Linux.
2. **El "no soportado" de su tipo:** `NV_ERR_NOT_SUPPORTED`, `NVL_ERR_NOT_SUPPORTED`, `false` o `NULL`.

Un stub que devuelve un entero sin entrada en `POLICY` es un error del generador, porque no hay un valor honesto por defecto. Las variables que indican si existe una función (`os_cc_*`, `os_tdisp_enabled`, `os_dma_buf_enabled`, `os_imex_channel_is_supported`) valen `NV_FALSE`.

Cada stub registra su primera llamada con `nvxnu_stub_hit()` y la marca `NVRM-xnu: STUB <función>`, la misma del kext del fork. Así las medidas de K0d se pueden repetir con nuestro controlador. La tabla completa, con el valor y el origen de cada uno, está en `kernel/xnu/gen/stubs.csv`.

**Precisión sobre D-K16.** De los 19 símbolos que solo existen con `NV_LINUX`, los de cgroups siguen el fallback de NVIDIA para los otros unix. En uno de ellos eso es un éxito auténtico, no fingido:
- `os_dmem_cgroup_try_charge` devuelve `NV_OK` con el pool a `NULL`. Sin controlador de cgroups no hay límite que superar.
- `memacct.c` guarda ese pool y luego lo descarga con `os_dmem_cgroup_uncharge`, que no hace nada.

**No se generan como stub:**
- Las 33 utilidades de NVLink/NVSwitch (memoria, cadenas, locks, tiempo, impresión), porque un lock o un `memcpy` no tienen una respuesta "no soportado". Se escriben de verdad.
- `os_get_cpu_frequency`, que K0b planeaba como stub. Linux la mide, y XNU conoce la frecuencia del TSC.

## D-K17. Dos lados que no se mezclan

Las cabeceras de NVIDIA y las de `Kernel.framework` no conviven en la misma unidad de compilación: chocan tipos y macros (`bool`, `NULL`, `PAGE_SIZE`, `min`/`max`). Por eso la capa tiene dos lados.

- **Lado NVIDIA (`kernel/xnu/src`, `kernel/xnu/gen`).** Incluye solo cabeceras de NVIDIA y `nvxnu_kpi.h`, compila con los flags del RM y se puede comprobar en la nube.
- **Lado XNU (`kernel/xnu/kpi`).** Incluye solo `Kernel.framework` y `nvxnu_kpi.h`, y solo compila en el Mac con el SDK.
- **`nvxnu_kpi.h`** es una interfaz C estrecha (tipos de ancho fijo, punteros opacos) entre los dos lados. Es el equivalente de lo que `kernel-open` hace en Linux, pero con una frontera explícita.

## Cómo se reproduce

```
python3 kernel/inventory/gen_rm_prototypes.py <ogkm> <k0c-out> kernel/inventory/ogkm-620.70.06-rm-undefined-macho.txt kernel/inventory/ogkm-620.70.06-rm-prototypes.csv
python3 kernel/xnu/gen_stubs.py kernel/inventory/ogkm-620.70.06-rm-prototypes.csv kernel/inventory/ogkm-620.70.06-rm-undefined.csv kernel/xnu/gen
bash kernel/xnu/build_layer.sh <ogkm> <k0c-out> <salida>
```

`<k0c-out>` es la salida de `kernel/k0c/build_rm_macho.sh`. Para generar las declaraciones hacen falta libclang 18 y `pip install clang==18.1.8`. Los stubs y la compilación funcionan igual en el Mac (`xcrun clang`).
