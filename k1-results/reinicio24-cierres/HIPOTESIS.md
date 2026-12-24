# Brave y Terminal cerrados a la vez al hacer clic derecho (24-dic 02:41Z): hipótesis

Sin registros todavía; ninguna probada. Se confirman con `./recoger.sh` (tramo por defecto: el del cierre).

Dos apps distintas solo comparten: macOS (WindowServer, jetsam, launchd), el núcleo y nuestros kexts, y el mismo código
de usuario (NVGMetal, libnvg_abi) cargado en cada una. Un Xid de un canal mata a su dueño, no a otra app.

| Hipótesis | Línea que la confirma (resumen.txt) |
|---|---|
| Falta de memoria: macOS mata las dos | `memorystatus` / `Jetsam` con Brave o Terminal en la sección "falta de memoria"; JetsamEvent en informes |
| Mismo fallo nuestro en las dos al abrir el menú (NVGMetal/libnvg_abi) | dos .ips con `imágenes nuestras` y la misma pila en `hilo que cae` |
| Algo externo las cierra (una señal) | `quién mandó señales` con `sent by <proceso>` para ambas |
| WindowServer cae o se reinicia (cierran todas, no solo dos) | .ips de WindowServer, o `desde` de WindowServer posterior al cierre |
| Xid / canal de la GPU compartido por el compositor | `Xid` o `GspRm` en la sección 2 en los segundos del cierre |
| Rechazo de reserva al crear la ventana del menú | `HEAP32` / `_REFUSED` justo antes del cierre |

El cambio de kext de reinicio24 en el mapeo DMA (8e806771) daría pánico o corrupción, no el cierre limpio de dos apps:
poco probable.

## Parte de Metal (NVGMetal, 24-dic, sin registros)

NVGMetal se carga en todo proceso que abre un MTLDevice: WindowServer, el proceso GPU de Brave y cualquier app cuyo
CoreAnimation use Metal. Un menú contextual crea una ventana pequeña con desenfoque de fondo. Ese desenfoque lo pinta
WindowServer, que pide texturas temporales nuevas y una IOSurface para la ventana.

Lo que entró nuevo en NVGMetal con reinicio24 (refactor, 23-dic; revisado otra vez en la nube: sin fallo visto):
- `nvg_dev_place` (bb4c7923): una sola cadena de colocación para imágenes y búferes. Los búferes ahora también
  reintentan el bind y pueden volver a VRAM.
- Pool único de temporales de render (14c433c6): stand-ins, gemelos de tile y copias de framebuffer fetch.
- Interruptores quitados (467c2e0b), con su valor por defecto fijado: no cambia la conducta.

| Hipótesis de Metal | Línea que la confirma |
|---|---|
| WindowServer recibe nil al crear una textura del menú (VRAM o tabla RM llena) y cae: macOS cierra la sesión | `.ips` de WindowServer con `NVGMetal` en la pila; en su registro, `nvg: … refused (…) after N room(s)` justo antes |
| Fallo en el código nuevo de reinicio24 | `hilo que cae` con `tmp_take`, `tmp_give`, `standin_make`, `nvg_dev_place` o `nvg_place` |
| La tabla de objetos RM de vfd se llena en un proceso compartido (WindowServer) y todo devuelve ENOSPC | `HEAP32_REFUSED`/`ENOSPC` en el registro de WindowServer. Su arreglo, 19dd6615 (262144), no va en reinicio24 |
| Command buffer fallido en WindowServer (stand-in rechazada) que lo detiene | `nvg: … stand-in` o `command buffer failed` del pid de WindowServer |
