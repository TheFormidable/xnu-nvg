# 08. Estrategia de migración componente por componente

> **Nota (22-dic-2026):** Documento de diseño de principios de diciembre: explica por qué está hecho así, pero sus frases sobre lo que falta o no se ha probado ya no valen. El estado actual está en el [README](../../README.md) y lo que falta en [PENDIENTES](../../docs/PENDIENTES.md).

**Parte de:** [00-INDICE.md](00-INDICE.md) · **Estado:** propuesta, nada ejecutado · **Fecha:** 2026-12-03

## 1. Reglas de la migración

1. **La referencia no se toca como sistema.** El plugin la referencia 3.0.53 instalado, sus kexts y WindowServer siguen igual en todas las fases hasta que Isaac decida lo contrario. Es la referencia experimental y el mecanismo de recuperación.
2. **Un componente cada vez**, con una puerta de entrada y una de salida medidas en la RTX 5050.
3. **Opt-in antes que por defecto**, y siempre con vuelta atrás que no requiera reinstalar.
4. **Sin fallback silencioso** en ninguna fase: si NVGMetal no puede, lo dice; no se pasa en silencio a la referencia.
5. **Prioridad:** el grupo E tiene la última prioridad. Las fases M1-M2 avanzan sobre todo en CPU y no piden ventanas de GPU propias; lo que necesitan de la GPU se agrupa en las ventanas de los demás grupos.

## 2. Matriz de sustitución

| componente | hoy (ruta propietaria) | sustituto | fase | papel de la referencia después |
|---|---|---|---|---|
| traductor AIR→SPIR-V (metal2vulkan, la referencia/LGPL) | cargado y usado **[DF]** | AIR→NVVM + SPIR-V portador (S1) / GLVC calculado (S2) | M2 | oráculo de validación |
| emparejamiento FNV del interposer | **[DF]** | identidad propia de shader | M2 | — |
| plugin Metal (frontal + modelo de ejecución) | referencia, rama `claude/nvmtl-proprietary-backend` | NVGMetal (frontal + nvg-core) | M3-M4 | referencia de comportamiento y recuperación |
| herencias NVK del plugin (sombra de tabla, dummies, witness, una cola) | **[DF]** | no existen en NVGMetal ([01](01-contrato-metal.md) §5) | M3 | — |
| presentación por copia | **[DF]** | import de IOSurface en VRAM (P1) | M5 | el kernel de la referencia sigue asignando y siguiendo superficies |
| interfaz con el kernel | llamadas IOKit repartidas en `nvrm_backend.c` | RMT + adaptador `legacy-v0` | M1 | `legacy-v0` quitado el 19-dic (PC4); queda `xnvg-v1` |
| vídeo (NVEncVT, dylibs nvdec/nvenc) | **[DF]** | NVGVideo sobre Vulkan Video | M7 | alternativa hasta pasar la batería de vídeo |
| kexts NVRM/NVRMFB/NVAccel/NVRMAGDC, GSP | referencia | controlador XNU propio con RMT | K (futuro) | arranque alternativo |
| audio NMHDA | reference | extensión DriverKit o kext propio | K (futuro) | ídem |
| empaquetado e instalación | paquete de referencia; activación por run | paquete propio de xnu-nvg (runtime + NVGMetal), instalado junto a la referencia | M6 | el paquete de la referencia sigue instalado |
| WindowServer | reference (AIR→NIR, NVK) | NVGMetal | W (última) | — |

## 3. Fases

### M0. Congelar la referencia
- Etiquetas y snapshots reproducibles (con el grupo G): el plugin instalado 3.0.53, `claude/nvmtl-proprietary-backend` e48d686, `stage145-metal-proprietary` b055341, y sus bundles por run.
- **Salida:** cualquier run de MetalTest del informe se puede repetir con el mismo binario.

### M1. Contratos, especificaciones y pruebas (casi todo CPU)
- `include/nvg_api.h` (NGI v1) y `include/nvg_binding_abi.h` en xnu-nvg; `nvg_runtime_caps` implementado sobre el ICD.
- Extraer RMT: `native/rmt.h` + `native/rmt_legacy.c` desde `nvrm_backend.c`, sin cambiar comportamiento; suite de conformidad RMT ([04](04-contrato-xnu-nvg-kernel.md) §7).
- Censo de SPI con el plugin actual en modo registro ([01](01-contrato-metal.md) §2.2).
- Tabla de capacidades inicial generada desde la lista real del ICD.
- Pruebas nuevas en MetalTest que pide el grupo D y que NVGMetal necesita (referencia de imagen, ULP, frames en vuelo, contadores antes/después).
- **Salida:** la ruta propietaria actual de la referencia pasa por NGI (solo la apertura y las capacidades) sin cambios en MetalTest; RMT `legacy-v0` pasa su suite; el censo cubre MetalTest, una app SwiftUI, Safari y un juego.
- **GPU:** una lectura dentro de la próxima ventana agrupada: lista de extensiones y features del ICD, y la suite RMT de hardware.

### M2. Independencia de SPIR-V (la ejecuta el grupo A)
- S1 (SPIR-V portador con identidad) y después S2 (GLVC calculado) según [03](03-interfaz-plugin-xnu-nvg.md) §5.
- **Salida:** con NVGMetal o con el plugin de la referencia en modo propietario, `libnvmtl_translate.dylib` no se carga y MetalTest `tests` + escena pasan con imagen de referencia.

### M3. NVGMetal: cómputo
- Frontal + nvg-core con dispositivo, buffers, heaps, colas, command buffers, encoders de cómputo y blit, eventos, hazards, asignador, telemetría v2. Cargado solo con `--nvmtl-plugin`.
- **Salida:** las pruebas de cómputo de MetalTest pasan igual que con la referencia; CPU por dispatch ≤ 9,0 µs (objetivo cercano a 1,9 µs); cero barreras de diagnóstico; 0 Xid; ningún objeto RM vivo al cerrar.

### M4. NVGMetal: gráficos
- Texturas, samplers, render passes, argument buffers tier 2 y heap bindless, ICB, MetalFX espacial y temporal por la ruta de shaders normal, mesh shaders nativos si el ICD los ofrece.
- **Salida:** MetalTest `tests` completo (≥ 45 PASS de la ruta propietaria actual) y escena offscreen 1080p/1440p/4K con imagen de referencia; FPS iguales o mejores que la ruta propietaria de la referencia en las mismas condiciones.

### M5. Presentación
- IOSurface P1 con holds R10 y caché de imports ([05](05-iosurface-presentacion.md)). Requiere que xnu-nvg implemente R9/R10 sobre el kext de la referencia.
- **Salida:** ventana 1080p con coste de presentación ≤ +0,25 ms de GPU, sin frames a medias, matriz de frames en vuelo 1-4, WindowServer intacto.

### M6. Opt-in por app
- Paquete propio instalado junto a la referencia; el plugin de la referencia actúa como selector con la lista de apps ([07](07-inicializacion-recuperacion-telemetria.md) §1.3). Requiere un cambio pequeño en el plugin de la referencia (el selector), que es la única modificación de la referencia en todo el plan.
- **El selector es temporal** (decisión de Isaac): NVGMetal no depende de él en ningún punto (no lo enlaza, no lo llama, no lee nada suyo salvo la cesión inicial). Se retira en M8, cuando el IOAccelerator nombra NVGMetal directamente.
- **Salida:** un juego Metal nativo, una demo de Unity/Unreal y un juego por D3DMetal funcionan con NVGMetal; prueba larga ≥ 2 h y dos apps a la vez sin Xid ni fugas; recuperación L1 etapa 1 demostrada con un fallo provocado en una app de prueba.

### M7. Vídeo
- NVGVideo sobre Vulkan Video si el ICD lo ofrece ([06](06-video-audio.md)).
- **Salida:** batería de vídeo; AV1 en Blackwell si la decodificación pasa.

### M8. Por defecto para apps
- El selector se invierte: todas las apps a NVGMetal salvo exclusiones; WindowServer sigue en la referencia.
- **Salida:** semanas de uso diario de Isaac sin regresiones, y decisión explícita de Isaac.

### K. Controlador XNU propio (pista separada)
- **K0, autorizada desde el 2026-12-03:** diseño e investigación. Formalizar RMT, escribir las especificaciones de comportamiento, inventariar las interfaces RM/GSP y estudiar el port desde NVIDIA open-gpu-kernel-modules 620.70.06. Sin cargar nada en el kernel del Mac.
- **K1 en adelante, no autorizada todavía:** sustitución física del kext operativo. Empieza cuando se cumplan las condiciones de estabilidad. Primero RM+GSP+RMT con arranque alternativo; después framebuffer, acelerador (IOSurface) y audio.
- **Salida de cada paso:** suite RMT completa y todas las salidas de M3-M7 repetidas sobre el kernel nuevo.

### W. WindowServer (última)
- Requisitos del informe §11: zero-copy, recuperación sin perder la sesión, cobertura completa de shaders de WindowServer por AIR→NVVM, estabilidad multiproceso y arranque sin Python. Regla permanente de Isaac: no romper WindowServer.

## 4. Dependencias con los otros grupos

| grupo | qué necesita E de él | qué le da E |
|---|---|---|
| A (AIR→NVVM) | S1/S2, identidad de shader, Binding ABI v2 | la interfaz `nvg_shader_blob` estable |
| B (rendimiento) | medición de barreras, colas, caché | separación corrección/diagnóstico y colas por familia en el diseño |
| C (presentación) | causa del 100 Hz, viabilidad del import en VRAM y layout de NVAccel | contrato P1/P2/P0 y definiciones completado/presentado/descartado |
| D (MetalTest) | referencia de imagen, ULP, contadores antes/después, `--nvmtl-plugin` con NVGMetal | esquema de telemetría v2 |
| F (CUDA) | módulo `cuda` cargable bajo demanda | contrato de módulos opcionales y memoria compartida por tokens |
| G (consolidación) | repo canónico y snapshots | ubicación propuesta del código ([03](03-interfaz-plugin-xnu-nvg.md) §7) |

## 5. Riesgos

| riesgo | efecto | mitigación |
|---|---|---|
| el ICD no ofrece `descriptor_buffer`, `shader_object`, `pipeline_binary` o `video` | cambia cómo se hace el binding, la entrada de shaders o el vídeo | el diseño tiene una ruta sin cada una; se decide al leer la lista real (M1) |
| las SPI privadas de Metal cambian con macOS | el frontal deja de funcionar en una versión nueva | censo de SPI repetible por versión de macOS; selector desconocido siempre registrado |
| el layout de las IOSurface de NVAccel no se puede expresar en Vulkan | no hay P1 | P2 (copia VRAM→VRAM) como paso intermedio, contado |
| reconstruir el dispositivo tras un fallo no es seguro para Metal | sin recuperación transparente | etapa 1 (contenida) es suficiente para producción; etapa 2 solo con prueba |
| la migración compite con gaming | retrasa A-D | E avanza en CPU y no pide ventanas propias hasta M3 |
