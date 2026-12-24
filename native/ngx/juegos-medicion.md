# DLSS y Frame Generation en juegos: cómo medir y por dónde llegar

> **Nota (24-dic-2026):** la refactorización movió ficheros. `air2nvvm.cpp` está en `shader/nvvm_graphics/air2nvvm/src/`, las carpetas `s145`–`s148` se retiraron (lo vivo en `native/ngx/`, `native/inproc/cubin/`, `tools/cuinit/`) y las sondas Python de la raíz se borraron. Las rutas antiguas que siguen aquí son historia.

**Grupo F · 2026-12-04 · Estado: plan, nada medido aún en juegos.**

Lo validado hasta hoy está en la sonda (`test_rt_probe`, K-UVM §12–§13): SR, DLAA, RR, FG y MFG son correctos contra una
referencia de CPU sobre NVGRM. Eso no dice nada de FPS. Este documento fija cómo se mide en juegos y qué falta para
que un juego llegue a llamar a DLSS.

## 1. Reglas de medida (valen para cualquier ruta)

Cada ejecución da cuatro columnas que nunca se mezclan:

| Columna | Qué es | De dónde sale |
|---|---|---|
| **Nativo** | FPS renderizados a la resolución de salida, sin escalado ni generación | tiempos de presentación del juego sin DLSS |
| **SR/DLAA** | FPS renderizados a la resolución interna, más la resolución interna y la de salida | presentaciones con DLSS SR (o DLAA a resolución nativa) |
| **FG/MFG** | FPS presentados con fotogramas generados, siempre junto a los FPS base de los que salen (2× o 4×) y la latencia | presentaciones con DLSS-G; los generados se cuentan aparte |
| **Calidad** | captura de un fotograma fijo frente a la referencia nativa | lo mismo que la sonda, sobre la escena del juego |

- Los FPS de FG **no** son FPS nativos y nunca se presentan como tales. Un resultado de FG sin su base y sin latencia
  no se publica.
- Por fila: FPS medio, 1 % low como `low1_mean` (media de los intervalos del 1 % de fotogramas más lentos, la definición
  de MetalTest `frame_interval_ms`), y los percentiles p50/p99/p99.9 del tiempo de fotograma (frame pacing), 60 s después de 30 s de calentamiento, la misma
  escena y la misma resolución de salida, tres repeticiones.
- Guarda como en todas las rondas: WindowServer, Xid y contadores antes y después. Si falla, la fila no cuenta.
- Mismo arranque y misma build en todas las columnas de una tabla. Se anota rama, commit y boot-args.

## 2. Por dónde llega un juego a DLSS en este Mac

En el Mac (hackintosh x86_64 con AMD Ryzen 5 5500, macOS 26.7.3) no hay ningún juego instalado que use DLSS: Asphalt 8+, Angry Birds Reloaded
y sklauncher (Minecraft). Ningún juego de macOS llama a NGX. Hay dos rutas posibles:

**R1. MetalFX → DLSS dentro de NVGMetal (juegos de Mac).** macOS 26 trae en MetalFX tres objetos que corresponden uno
a uno a lo que ya validamos:

| MetalFX (SDK macOS 26) | DLSS (NGX) | Entradas que da el juego |
|---|---|---|
| `MTLFXTemporalScaler` | DLSS SR / DLAA | color, profundidad, vectores de movimiento, jitter, reset |
| `MTLFXTemporalDenoisedScaler` | DLSS Ray Reconstruction | lo anterior más normales, albedo, rugosidad |
| `MTLFXFrameInterpolator` | DLSS Frame Generation | color anterior y actual, profundidad, movimiento, UI aparte, delta de tiempo |

MetalFX temporal ya funciona sobre NVGMetal con la implementación de Apple por shaders (censo SPI, `extra` PASS,
`metal/docs/10`). El puente usaría NGX en lugar de esos shaders, solo si `supportsDevice:` y las entradas coinciden, y
nunca fingiría un resultado. Ventaja: reutiliza lo validado y no toca el juego. Límite: los juegos de Mac que usan
MetalFX suelen ser solo arm64, y este Mac es x86_64 (Ryzen). Antes de escribir nada hay que encontrar un juego x86_64 que cree
un `MTLFXTemporalScaler` o un `MTLFXFrameInterpolator`; el censo SPI lo puede confirmar sin tocar nada.

**R2. Juegos de Windows por Wine + DXVK/vkd3d-proton + nuestro ICD Vulkan + dxvk-nvapi (como en Linux).** Es la ruta
con más juegos DLSS: el juego habla D3D11/12, DXVK o vkd3d-proton lo pasan a Vulkan, nuestro ICD es el driver real de
NVIDIA, y dxvk-nvapi expone DLSS/Reflex a partir del mismo NGX. Exige un Wine de macOS que cargue un ICD Vulkan real
(no MoltenVK) y que dxvk-nvapi encuentre NGX. Es trabajo grande y no está empezado.

**Recomendación:** empezar por la columna **Nativo** ya, que no depende de DLSS (Asphalt 8+ y la escena de MetalTest,
con la herramienta de FPS del grupo Metal, en sus ventanas exclusivas). Para DLSS, R1 primero si aparece un juego
x86_64 con MetalFX; si no, R2, que es la que da catálogo. **Decisión de Isaac (2026-12-04): las dos rutas, pero ahora no son la prioridad.** R1 avanza solo en CPU ([metal/docs/13](../../metal/docs/13-puente-metalfx-ngx.md), traducción con pruebas de host); R2 no se empieza todavía.

## 3. Qué queda preparado para la próxima ventana de GPU

- Este protocolo, para que las tablas de cualquier grupo usen las mismas columnas.
- Comprobar en el arranque con NVGMetal: `MTLFXTemporalScalerDescriptor supportsDevice:` y
  `MTLFXFrameInterpolatorDescriptor supportsDevice:` sobre nuestro dispositivo (solo lectura, sin GPU).
- Nativo: `s148/fps/native-fps.sh TAG "Asphalt 8+" 30 60` (y lo mismo con cualquier app Metal). Lee los tiempos de
  presentación del Metal Performance HUD de Apple (`MTL_HUD_ENABLED=1 MTL_HUD_LOG_ENABLED=1`, solo para ese lanzamiento
  con `open --env`), descarta el calentamiento y da media, p50, p99, p99.9, FPS medio, 1 % low y 0,1 % low, más el
  tiempo de GPU. Guarda: WindowServer y Xid antes y después. La escena de MetalTest ya tiene su propio informe
  (`s145/metaltest-run.sh`). Necesita la ventana exclusiva de FPS del grupo Metal. Sin probar todavía: si la app ignora
  las variables (sandbox), el resumen dice NO FRAMES en vez de inventar un número.
