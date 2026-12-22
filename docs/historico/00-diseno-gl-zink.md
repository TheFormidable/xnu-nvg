# NVGGL: diseño de OpenGL sobre el Vulkan propietario

> **Nota (22-dic-2026):** Histórico: la ruta Mesa Zink se sustituyó por el GL propietario de NVIDIA (NVGGL) y su código se quitó el 22-dic. El estado actual está en el [README](../../README.md) y lo que falta en [PENDIENTES](../PENDIENTES.md).

Decisión de partida (Isaac, 10-dic): reescribir hasta la paridad funcional con la referencia (`docs/historico/PARIDAD-REFERENCIA.md`, fila
«OpenGL/Zink»), con la pila propia. Reglas: no simular GPU, RM ni fences; no parchear librerías NVIDIA; no anunciar lo
que no existe; NVK/NAK fuera; el código de la referencia (PolyForm Noncommercial) solo como guía.

## 1. Qué hace la referencia (guía, `docs/ZINK-OPENGL.md` y `zink/` de la rama de referencia)

1. El acelerador nombra `NVKZinkGLDriver.bundle` en `IOGLBundleName`; GLEngine lo carga como renderer GLD.
2. Cada entrada GLD salta al renderer de Apple salvo crear/destruir contexto; tras crear, un adaptador CGL sustituye la
   tabla de despacho del contexto (975 miembros públicos de `GLIFunctionDispatch`, generados de las cabeceras del SDK).
3. Zink (Mesa) ejecuta GL sobre **su** Vulkan (NVK privado), dibuja fuera de pantalla y copia a la superficie de la ventana.
4. Un «guard» comprueba la forma de las estructuras privadas de GLEngine antes de leerlas; si no cuadra, el contexto
   se queda con Apple.

Lo que aquí cambia: el Vulkan de debajo es el ICD propietario (por NGI), no NVK; los offsets privados de GLEngine no se
heredan (son observaciones de la referencia en otras compilaciones): se miden de nuevo en 24H241.

## 2. Arquitectura propia

```
app GL -> OpenGL.framework -> GLEngine -> [GL3] bundle NVGGL (renderer GLD) -> adaptador de contexto
                                                     |                                  |
                                    Mesa st + Zink (tag fijado, MIT)           [GL2] presentación
                                                     | libvulkan.1.dylib (gl/vkloader)          |
                                          NGI: nvg_runtime_vk  ->  ICD propietario 620.70.06 ----+--> IOSurface (nvg_surface_import)
```

- **Shaders**: Zink emite SPIR-V y lo compila el propio driver (ruta oficial de NVIDIA, sin NAK). La ruta AIR→NVVM es
  de Metal y no interviene. Hipótesis a probar en GL1: el ICD en proceso acepta SPIR-V gráfico sin cambios (pb40 lo
  hizo con SPIR-V portador).
- **Presentación**: Zink dibuja en una imagen propia; el intercambio copia al plano de la IOSurface importada con la
  misma ruta que NVGMetal (`nvg_surface_import`/`nvg_surface_publish`, NGA para las esperas). Se reutiliza el
  contrato, no se duplica la lógica: se decide en GL2 si es un módulo compartido con `metal/core/nvg_present`.
- **Un solo runtime ELF por proceso** (decisión del 03-dic): NVGGL abre el mismo `nvg_runtime` que NVGMetal, CUDA y NGX.
- **Selección**: el OpenGL de Apple sobre NVGMetal sigue siendo el predeterminado. NVGGL entra como clave nueva
  (`nvgl`) de la publicación de NVGA en GL3, nunca por defecto, y con retirada en caliente (`apple`) como hoy.

## 3. Fases

| fase | qué | dónde se prueba | estado |
|---|---|---|---|
| GL0 | techo de reclamos (`gl/caps`) y entrada Vulkan para Zink (`gl/vkloader`) | host (nube) | **hecho en este PR** |
| GL0b | medir lo que falta: `VkPhysicalDeviceLimits`, subgrupos y las estructuras de features que el volcado no lee (TransformFeedback, ConditionalRendering, CustomBorderColor, DepthClipEnable, Image2DViewOf3D); regenerar `gl-claims` | Mac, sin K1 de GPU si el volcado ya corre | pendiente: pedido en §5 |
| GL1a | Mesa Zink compila **sin parchear Mesa** con cabeceras `MoltenVK/` que no definen `MVK_VERSION` (`gl/zink/mvk-shim`, `gl/zink/build_zink.sh`, Mesa 25.3.6 porque 26.x pide Python 3.10); `gl/vkloader/build_macos.sh` construye la `libvulkan.1.dylib` | Mac, sin GPU | Zink compila en el Mac (hilo del Mac); la `libvulkan.1.dylib` sin ejecutar |
| GL1b | sonda que crea una pantalla Zink sobre `libvulkan.1.dylib` y dibuja un triángulo sin ventana; decidir el frontend gallium (EGL surfaceless de Mesa, estado `st` directo, o ambos) con una sonda de cada uno | K1 | pendiente |
| GL2 | presentación a IOSurface, esperas, tamaño de ventana, doble búfer, frente (`glFlush` con dibujo en pantalla) | K1 | pendiente |
| GL3a | tabla de despacho del contexto: `gl/gld/gen_dispatch.py` (cabeceras públicas del SDK, sin offsets privados), thunks que sueltan el `GLIContext` y llaman al procedimiento de Mesa del mismo nombre GL; un miembro sin nombre resuelto no se llena ni se inventa | host con cabeceras de prueba; Mac para el SDK real (`python3 -I gl/gld/gen_dispatch.py --headers "$(xcrun --show-sdk-path)/System/Library/Frameworks/OpenGL.framework/Headers" --out /tmp/gld`, comparar el recuento de miembros) | generador hecho, sin correr contra el SDK |
| GL3b | bundle GLD + adaptador de contexto: censo de `AppleMetalOpenGLRenderer`/GLEngine/CGL en 24H241 (nombres exportados ya en `gl/macos-24H241`), política de miembros sin servir, guard de layout, clave `nvgl` en NVGA | Mac (censo, sin GPU); K1 | pendiente |
| GL4 | conformidad: lista de extensiones GL realmente respaldadas, `GL_RENDERER` honesto, corpus de apps (juegos GL, Firefox, Blender) | K1 | pendiente |
| GL5 | rendimiento: subidas de búfer sin espera, ZCULL, cola de presentación | K1 | pendiente |

### Política de miembros sin servir (GL3b, decisión propuesta)

La tabla de un contexto nunca es mixta: o NVGGL sirve **todos** los miembros que el perfil del contexto puede alcanzar, o el
contexto se queda con el renderer de Apple **antes de tocar nada** (como la guarda de la referencia, pero la decisión es nuestra). El
generador da `served[]` y los nombres de los miembros; el adaptador compara contra la lista de miembros del perfil (legacy 2.1 o
core 3.2/4.1) y registra por qué rechazó. Los miembros que ningún nombre alcanza (`dispatch-map.json`) se resuelven con una
segunda fuente de nombres (prototipos de `gl3.h`/`gl.h`/`glext.h`, nombre sin guiones bajos ni mayúsculas, sufijo de proveedor
solo si no hay ambigüedad), y los que sigan sin nombre se listan para decidirlos uno a uno, no se rellenan con una función vacía.

## 4. Techo de reclamos medido en GL0

`gl/caps/check_gl_claims.py` evalúa los requisitos de Zink por versión (docs.mesa3d.org, leídos el 10-dic; releer contra el
tag fijado) contra `metal/caps`. Resultado: ninguna versión refutada, GL 4.6 como candidato máximo; ninguna versión
«medida entera» porque faltan límites y cuatro estructuras de features (GL0b). Por reglas del proyecto cada versión
queda en `pending` y ningún `GL_VERSION` se anuncia hasta que una prueba en GPU con evidencia la ponga `on`.

## 5. Pedido al Mac (sin GPU, para GL0b y la parte de compilación de GL1)

1. Extender `nvg_caps_dump` para volcar `VkPhysicalDeviceLimits`, `VkPhysicalDeviceVulkan11Properties.subgroup*` y las
   estructuras de features listadas en GL0b; ejecutarlo con el runtime ya abierto y guardar el JSON en `metal/caps/`.
2. Comprobar que existe un compilador Meson/Ninja y las cabeceras Vulkan 1.4 (`Vulkan-Headers 1.4.370` ya están) para
   compilar Mesa Zink; confirmar qué opción de Mesa sustituye a `-Dmoltenvk-dir` sin parchear Mesa (apuntarla al directorio
   que contenga nuestro `libvulkan.1.dylib`).
3. Listar con `nm -gU` los exports de `AppleMetalOpenGLRenderer` y de `GLEngine` en 24H241 (solo nombres, base del GL3).

## 6. Lo que no se hace

- No se porta NVK ni NAK; no se enlaza MoltenVK ni el Vulkan de la referencia.
- No se vendorizan Mesa ni sus cabeceras: tag fijado y descarga en el script de compilación de GL1.
- No se declara OpenGL acelerado ni versión alguna mientras `gl-claims-620.70.06.json` tenga `claims_on: []`.

## Ruta E: GL propietario de NVIDIA (decisión de Isaac, 12-dic)

Por la norma de "lo propietario primero", OpenGL pasa a ser el GL de NVIDIA (libEGL_nvidia + libnvidia-eglcore, del
mismo cierre ELF del runtime). Zink queda solo como respaldo. NVGGL hace el papel de libEGL (glvnd) para un único
vendor: llama a `__egl_Main` (ABI de vendor EGL 0.2, `gl/egl/nvg_eglabi.h`) y usa `getProcAddress` del vendor para
EGL y GL. Inventario 620.70.06: libEGL_nvidia exporta `__egl_Main`; ni él ni eglcore importan nada de
libGLdispatch/glvnd, y eglcore se carga con dlopen desde libEGL_nvidia.

| Fase | Qué | Estado |
|---|---|---|
| E1 | `gl/egl/egl_probe.c`: plataforma device, pbuffer, contexto GL 3.3 core, triángulo en FBO y lectura por CPU | **PASS en K1** (RTX 5050, GL 3.3.0 NVIDIA 620.70.06, 0 píxeles erróneos), PR #230 |
| E2 | drawable en la memoria de la IOSurface (`GL_EXT_memory_object_fd` con el fd de `nvg_runtime_surface`), swap = present | **PASS en K1** (ronda 9): import correcto; el GL no admite tiling lineal, así que dibuja en una textura optimal y la GPU copia a la IOSurface por un buffer (0 píxeles distintos). La imagen sale invertida en Y y se voltea al presentar. Falta el cero copias y el present real |
| E3 | plugin GLD: `gen_dispatch` resuelve contra `getProcAddress` del vendor en vez de Mesa | resolver `nvg_egl_resolve` hecho (una tabla para todos los contextos: las entradas de NVIDIA buscan su contexto actual). Falta el adaptador CGL (crear/destruir/hacer actual → contexto EGL) y la guarda de layout, en el Mac |
| E3a | `gl/cgl/cgl_takeover_probe.c`: contexto CGL con `disp` rellenada por `gen_dispatch` + `nvg_egl_resolve` | **PASS en K1**: GL_RENDERER NVIDIA, 916/975 servidos, triángulo correcto (PR #233) |
| E4a | `gl/cgl/gl_window_probe.m`: ventana Cocoa con `layer.contents` = IOSurface pintada por el GL de NVIDIA | **PASS en K1**: 60 fps, 1,5 ms de GL por cuadro (PR #235) |
| E4b | apps reales: `gl/gld/nvggl` (NVGGL.bundle en /Library/GPUBundles, publicado por NVGA con `nvga_ctl publish nvgl`) | E4b-0 hecho en host: reenvío espía de los 134 símbolos al renderer de Apple + registro de las llamadas GLD. Falta medir en K1 (requiere NVGA con la clave `nvgl`) y E4b-1 (rellenar la tabla con NVIDIA y presentar por IOSurface) |

NGI añade `nvg_runtime_egl` (entrada tipada `__egl_Main`, sin búsqueda genérica de símbolos).
