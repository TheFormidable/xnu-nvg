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
