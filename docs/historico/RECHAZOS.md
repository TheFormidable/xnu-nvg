# Rechazos de NVGMetal frente al driver de referencia (14-dic-2026)

> **Nota (22-dic-2026):** Inventario de mediados de diciembre, ya superado por [AUDITORIA-REFERENCIA.md](../AUDITORIA-REFERENCIA.md). El estado actual está en el [README](../../README.md) y lo que falta en [PENDIENTES](../PENDIENTES.md).

Inventario de lo que NVGMetal (frontal, nvg-core, air2nvvm) rechaza y Metal permite, comparado con lo que hace el driver
de referencia (solo como guía). "Hecho" = ya no se rechaza en `claude/nvga-24H241`, con pruebas en la nube. "Honesto" =
se sigue rechazando con el motivo porque aceptarlo sería simular o daría resultados distintos.

## Hechos

| Área | Rechazo anterior | Ahora | Cómo lo comprobamos |
|---|---|---|---|
| air2nvvm | `texture type texturebuffer_1d<uint/int>` (Minecraft 26.4 por MoltenVK: el compilador de macOS 15 llama así a `texture_buffer`) | Igual que `texture_buffer` | Mismo NVVM bit a bit que la fixture `texture_buffer` |
| air2nvvm | `compare sample with an offset` (PCF de sombras) | `llvm.nvvm.tex.fetch.compare.offset` | Firma sacada de la bajada del propio NVIDIA (SPIR-V → NVVM en CPU); compila a NVuc |
| air2nvvm | `compare gather with an offset` | `tex.gather.compare.offset` | Firma del oráculo NVIDIA |
| air2nvvm | `gradient sample with an offset or a reference` | `tex.fetch[.compare].grad[.offset]` | Firma del oráculo NVIDIA |
| air2nvvm | `quad_any` / `quad_all` | Ballot del quad entre los hilos activos | Compila a NVuc; cobertura MetalTest 81/81 |
| nvg-core render | Visibilidad Boolean; offset repetido en el pase; consulta partida por fence | Aceptados; se suman (CPU al completar) | `t_visibility` en lavapipe con validación |
| nvg-core render | `setViewport` ancho/alto 0; znear/zfar fuera de [0,1] | No dibuja (scissor vacío); se recortan | `t_lenient` |
| nvg-core render | `setScissorRect` fuera del target | Se recorta a la parte interior | `t_lenient` |
| nvg-core sampler | lodBias fuera de rango, lodMin/MaxClamp negativos, invertidos o NaN; mip/aniso en coordenadas de píxel | Se recortan / se ignoran | `test_textures` |
| Formatos | R8Unorm_sRGB, B5G6R5, BGR5A1, A1BGR5, ABGR4 | Formatos propios del driver con los mismos bits (R8_SRGB, R5G6B5, A1R5G5B5, R5G5B5A1, R4G4B4A4) | `test_core`, `test_textures` |
| Formatos | BGRA10_XR(_sRGB), BGR10_XR(_sRGB) | Como la referencia: RGBA16F y A2R10G10B10 en la GPU; CPU, IOSurface y textura sobre buffer siguen rechazados (otros bytes) | `test_core`, `test_textures` |
| nvg-core render + air2nvvm | `setViewports`/`setScissorRects` con más de 1 | Hasta 16. El pipeline cuyo vertex (o mesh) escribe `[[viewport_array_index]]` se crea con todos los viewports (multiViewport); el resto dibuja con el primero, como en Apple. Mesh: `set_viewport_array_index_mesh` (slot 5) | `t_viewports` (lavapipe, `gl_ViewportIndex`) |
| nvg-core render | Depth y stencil en texturas distintas | Depth32Float + Stencil8: el pase dibuja en una imagen intermedia Depth32Float_Stencil8; cada aspecto se copia (por buffer, Vulkan no copia entre formatos distintos) al cargar y de vuelta al guardar. La referencia no conecta el stencil | `test_fetch` (depth/stencil cargados, probados y guardados) |
| nvg-core render + frontal | Visibilidad acumulada (offset repetido) con buffer Private | Las consultas van a un buffer GPU y el kernel propio `nvg_vis_sum` (AIR en metal/shader/builtin, por la misma ruta AIR→NVVM→compilador NVIDIA) escribe cada suma tras el encoder. Sin capa de cómputo medida sigue rechazado con motivo | `t_visibility` (sustituto SPIR-V en lavapipe); GPU: `nvgmetal_render` visibility-private 8192/4096 OK (14-dic). Con el kernel también los buffers Shared/Managed suman en GPU: la suma en CPU al completar llegaba tarde para un blit del mismo command buffer (visibility-shared daba 0) |
| air2nvvm + nvg-core | Lectura/escritura de textura read_write/write en un nivel elegido por el shader (kernel, fragment y vertex), también desde argument buffers (Tier 2: escritura, lectura, tamaño) | Cada nivel tiene su vista de almacenamiento en el heap (set 2 binding 2, índices consecutivos); la entrada 31 de la tabla apunta al índice de cada slot y el shader lee el descriptor del nivel en el heap. Palabras del registro medidas en GPU (pb41sto cómputo, pb41v vertex: 0x82000; la regla de vertex de la palabra 42 pasa de const 0x2000 a layout f). Un argument buffer da el índice de heap: la vista de almacenamiento está en el mismo índice de binding 2; SASS igual que la del driver (SULD/SUST con c[0x0][0x270] + 0x82000 + 4·índice) | Compila a NVuc con el compilador NVIDIA; MetalTest 81/81, check_shader 22/0; GPU: `nvgmetal_compute` levels / levels-ab, `nvgmetal_render` vertex-levels |
| nvg_shader + reglas | Escritura a memoria y a texturas de almacenamiento desde vertex; mesh con recursos (buffers, texturas, heap de almacenamiento a nivel ≠ 0) y `setMeshTexture*`/`setMeshSamplerState*` | Medido en GPU (pb41vs ovst, pb41m omesh, 15-dic): el estado es solo +0x2dc = 5; reglas de registros: vertex set 0 imagen storage (desc 1) y heap escribible (flags 0x200); mesh = modelo 5268 con las reglas de vertex sobre el mismo layout (cambia w41 de la clase 0x201 = 0x2710). Un vertex/mesh que escribe sin ninguna carga de memoria sigue rechazado (sin exportar) | tlr igual que las reglas derivadas; sondas `vertex-writes`, `mesh-resources` (nvgmetal_render) |
| Frontal | setBytes de 0 bytes, reflexión de funciones enlazadas/visibles, A8 como destino | Ya hechos por otros hilos (e4e54db, 96fb25fc, 2541b59, 7944f13) | — |

## Honestos (siguen rechazados, con motivo)

| Rechazo | Por qué |
|---|---|
| ASTC, ETC2/EAC, PVRTC | La GPU no los decodifica; emularlos está descartado (usar BC1-BC7) |
| RG8Unorm_sRGB | El driver no tiene R8G8_SRGB; la referencia lo trata como unorm (color incorrecto) |
| Viewport con ancho negativo | Vulkan no puede espejar x |
| Depth y stencil en texturas distintas que no sean Depth32Float + Stencil8, multisample, con resolve o en pases por capas | No hay formato combinado con el mismo depth (Depth16) o falta la copia de esos casos; pendiente si aparece una app |
| Memoryless, imageblocks, tile shaders | Necesitan memoria tile (GPUs Apple) |
| Muestreo con elección de nivel/bias en tiempo de ejecución | Raro; pendiente |
| Funciones object (Metal 3) | Falta la etapa entera en core/frontal (set propio, pipeline object+mesh, draws); air2nvvm y nvg_s3_task_pipeline existen pero sin reglas de registros ni estado medidos |
| ICB codificados por GPU, mesh (Metal 3) | Ver docs/historico/TANDA-FUNCIONAL.md C6/C7 |

## Lo que más se rechaza en los K1 reales

No son de la API Metal: controles RM `0x20810107` (BINAPI) y `0x2080110b` (diagnóstico, inofensivos) y la importación de
IOSurface con pitch de 64 B (el driver pide 128; va por la ruta de copia).
