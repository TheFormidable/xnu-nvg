# Generaciones de NVIDIA: qué supone una RTX 50 y qué se comprueba sin tarjeta (1-ene-2027)

El driver 620.85.02 admite de Turing (GTX 16, RTX 20) a Blackwell (RTX 50). Esta es la revisión completa de lo que
nuestro código daba por hecho de la RTX 5050, la única probada, y cómo queda cada punto.

## Lo que se elige por generación y de dónde sale

| Punto | Antes | Ahora | Comprobado |
|---|---|---|---|
| Generación para el compilador de shaders | lista de números PCI por generación | la que da el driver: compute capability de `VK_NV_cuda_kernel_launch` (`nvg_shader_set_arch`); sin ella, el número PCI | sin tarjeta |
| Funciones que el compilador de NVIDIA no admite antes de la RTX 50 (`fptoui.sat`, `exp2`, `rint`, `round`, `i128` en `mad_sat`) | se le pasaban: sin NVuc (`nvg_s3_compile 4`) o el compilador se cerraba | escritas con otras operaciones (`X.preBlackwell`, air2nvvm) | 888 operaciones en cc 7.5, 8.6, 8.9 y 12.0 |
| Sección 0x3e del NVuc (color de un fragmento que solo escribe constantes, en sus cuatro palabras) | rechazada | aceptada, vacía o con el color | shaders del sistema y ws_ops.py (sample-positions y stencil-export de la 4060) |
| Tabla de saltos (16 y 0x1210) en vértices y teselación | rechazada | aceptada como en cómputo, por analogía y sin medir | ws_ops.py: rsqrt, rint y round en un vértice |
| Byte de generación del NVuc (+0x12) | se exigía el de la RTX 50 | cualquiera | 27e19ec |
| Instrucciones de sm_75 a sm_89 fuera de la tabla de memoria | tomadas como acceso a memoria | PLOP3, I2I, F2IP y UIMAD.WIDE: sin memoria (nvdisasm) | censo de 888 operaciones |
| Cabecera de texturas y warps por SM en las plantillas del dispositivo | las de la RTX 50: `hopperTextureHeader: true`, `warpsPerSM` 48 | cabecera V2 solo desde Hopper (open-gpu-doc: `clc997tex.h` no la tiene, `clcb97tex.h` sí), `false` en Turing, Ampere y Ada; 32 warps en Turing | sin tarjeta; en cc 8.9 no cambia las instrucciones de los shaders del sistema |
| Clases del RM (canal, copia, 3D, cómputo, vídeo, doorbell) | ya por familia (`NVG_CLASS_IS`) | igual | todas las de TU10x a GB20x en `g_gpu_class_list.c` de NVIDIA 620.85.02 |
| Motor de copia y canal del kernel | el RM elige de su lista | igual (Turing incluido) | ab5799f, 1ddeab0 |
| BAR1 y primer encendido | medido en la 5050 | por serie (ab5799f) | la 4060 movió su BAR1 igual |
| Rayos en GTX 16 (sin núcleos RT) | el dispositivo se crea sin ellos salvo que se pidan, y solo si el driver da aceleración y ray query | igual | lectura de código |
| Contexto de CUDA | el objeto del motor de copia solo con los valores de la RTX 50 (`{0, 0}`); la 4060 pide `{0, 1}` y se rechazaba; también los avisos del canal y las palabras de su memoria | los juzga el RM | causa vista en una 4060; arreglo sin tarjeta |
| CUDA | cubins de prueba sm_120 solo en sondas | el toolkit compila para la tarjeta presente | 1ddeab0 |
| Capacidades de cada formato de textura (muestrear, filtrar, dibujar, escribir, mezclar, BC) | tabla fija medida en la 5050 (`nvg_format_table.h`) | las responde el driver al crear el dispositivo (`vkGetPhysicalDeviceFormatProperties`, `nvg_format_from_driver`); la tabla solo vale antes de eso (pruebas de host). Lo que difiere de la 5050 sale en el registro: `nvg: formats: N differ…` | pruebas de host con lavapipe (66 formatos distintos, 0 fallos) |

## Prueba automática

`metal/shader/test_generaciones.sh <ws_pipelines> <libs de NVIDIA> <dirs de metallib>...` compila para cc 7.5, 8.6 y
8.9 todo lo que la RTX 50 compila: las 888 operaciones de `ws_ops.py` y cada función de cada metallib. Sale con 0 y
«GENERACIONES PASS» si ninguna generación rechaza nada que la RTX 50 acepte. paquete.sh la pasa antes de empaquetar.

## Lo que solo se sabe con la tarjeta

- Que se dibuje bien: los parámetros del dispositivo de las plantillas GLVC (`dp-templates`: formato de la cabecera de
  texturas, desplazamientos, warps por SM) y el bloque de estado de 748 bytes vienen de la 5050.
- Qué formatos responde el driver en cada serie: el registro `nvg: formats:` de la primera tarjeta que no sea la 5050
  lo dirá. Ya no hace falta medirlo: se usa lo que el driver conteste.
- Firmware GSP de Turing (`gsp_tu10x`), modos de pantalla de cada monitor, Xid, vídeo y rendimiento.
- ViewportToNDC, VTMTSComputeFunction y los metallib de 15.8.5 que rechazó la 4060 con cand15.3.

## Versiones de macOS (de Monterey a 27)

| macOS | Tablas del acelerador | Shaders del sistema en la prueba | Cargado alguna vez |
|---|---|---|---|
| 12 Monterey | sin datos: hace falta el KDK 12.7 de Apple | sin metallib | no |
| 13 Ventura, 14 Sonoma | iguales a 24H241 (kernel/accel/README.md) | sin metallib | no |
| 15 Sequoia (24H241, 24H350) | medidas | sí (24H241) | sí, RTX 5050 y RTX 4060 |
| 26 Tahoe (25G450) | medidas | sí (25G342 y 25G450) | sí, RTX 5050 |
| 27 | casi iguales (kernel/accel/README.md) | sin metallib | no |

Huecos concretos: el KDK de 12.7 y los metallib de /System/Library de 12, 13, 14 y 27 (se copian de un Mac o
de una máquina virtual con esa versión, y nunca se suben a un repositorio público). Además, hoy los binarios piden
como mínimo macOS 15: bajar a 12 es un trabajo aparte, sin empezar.
