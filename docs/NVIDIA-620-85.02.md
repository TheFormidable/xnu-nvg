# Migración XNU-NVG a NVIDIA 620.85.02

## Estado

`620.85.02` es ahora la versión predeterminada del orquestador y la etiqueta fijada para OGKM. NVIDIA exige que los módulos del kernel, el firmware GSP y los componentes user-space procedan de la misma versión. El tag oficial `620.85.02` está firmado y verificado por NVIDIA.

El 21-dic, reinicio15 arrancó con imagen sobre `.85.02` en la RTX 5050 (`k1-results/reinicio15-post/`). La validación no está completa: la tanda sigue en marcha (a las 23:08Z, 30 PASS, 1 FAIL, 9 SKIP y 0 Xid) y CUDA no se ha probado. La última validación física completa corresponde a `620.70.06`.

## Preparación en el Mac

Desde la raíz del checkout:

```sh
export NVG_DRIVER_VERSION=620.85.02
python3 prepare_driver.py --version 620.85.02 --download
git clone --no-checkout https://github.com/NVIDIA/open-gpu-kernel-modules.git vendor-local/ogkm-620.85.02
git -C vendor-local/ogkm-620.85.02 fetch --depth 1 origin f6913565e860631c94879f463d0f3e0a7e7da9e2
git -C vendor-local/ogkm-620.85.02 checkout --detach FETCH_HEAD
python3 kernel/k1/gen_firmware_profile.py --version 620.85.02 --firmware-dir vendor-local/620.85.02/firmware --validate-only
bash tools/build-independent.sh all
```

`prepare_driver.py` verifica el SHA-256 oficial del archivo `.run` antes de leer su payload. No ejecuta el instalador ni sus binarios. El firmware se extrae a `vendor-local/620.85.02/firmware/`; `manifest.json` registra versión, hash del archivo de origen y hashes/tamaños por blob.

Para instalar el firmware verificado:

```sh
sudo kernel/k1/install_firmware.sh 620.85.02
```

El instalador valida origen y copia, intercambia el directorio destino de forma transaccional y restaura la versión anterior si la operación falla.

## Qué valida el build

- Checkout limpio del commit NVIDIA OGKM `f6913565e860631c94879f463d0f3e0a7e7da9e2` (tag firmado `620.85.02`).
- Bibliotecas NVIDIA user-space con nombres `.so.620.85.02`.
- Firmware extraído del `.run` oficial y validado contra su manifiesto.
- Perfil GSP de XNU generado desde bytes reales, no desde tamaños/hashes de `.70.06`.
- Build NVGRM/K1, NVGDisplay, NVGA/NVGAControl, NVGFramebuffer y NVGUVM contra OGKM `.85.02`. NVGFramebuffer recibe `NVGFB_KAPI_VERSION` del mismo `version.mk` y no compila ni negocia contra la etiqueta antigua `.70.06`. NVGA y NVGAControl consultan `nvgRmPointers` y rechazan el attach si el RM no anuncia exactamente la versión para la que se compiló cada backend; K1 también rechaza mezclar bundles con marcadores de versiones distintas.
- Generación de stubs CUDA (`libcuda`, `libnvidia-ml`, PTX compiler) desde los SONAME de la versión seleccionada.
- CI host-side y pruebas de contrato/compilación sin cargar kexts. Los harnesses que compilan `nvxnu_firmware.c` reciben un header sintético de pruebas como dependencia de compilación; jamás se instala ni se usa en un K1 real.

No se mezclan OGKM, blobs GSP ni bibliotecas de versiones distintas. `620.70.06` se conserva como opción explícita de reproducción.

## Límite deliberado de NVML

El parser de la tabla interna de exportación NVML y las tablas de arquitectura/chip están medidas contra `libnvidia-ml.so.620.70.06`. En `.85.02`, el NVML propio conserva consultas generales basadas en RM (conteo, UUID, nombre, PCI, memoria y modo de cómputo), pero devuelve `NVML_ERROR_NOT_SUPPORTED` para arquitectura y tabla interna hasta auditar el binario `.85.02`. No se reutiliza la tabla histórica como si se hubiera comprobado que conserva el mismo layout.

## Pruebas que aún requieren el Mac/RTX 5050

1. Compilar todo el stack con SDK macOS 26 sobre Intel.
2. Confirmar versión RM/GSP en I/O Registry y logs de `XnuNvgRM`.
3. Arranque K1 desde USB con rollback listo.
4. Desktop/WindowServer, cambio de resolución/Hz, sleep/wake, BAR1, Vulkan `vkCreateDevice`, transferencia/fence y lectura de VRAM.
5. NVML general, CUDA/UVM, NGX/DLSS, Metal, OpenGL y apps Vulkan.
6. Recoger `tools/k1_collect.sh` y resultados `k1-results` antes de declarar `.85.02` estable.

Los fixtures sintéticos de CI sirven solo para compilar el consumidor del header; no son imágenes GSP ni permiten arrancar una GPU.
