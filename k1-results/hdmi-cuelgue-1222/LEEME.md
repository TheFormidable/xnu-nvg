# Cuelgue al desenchufar/enchufar el HDMI (22-dic 17:38 local, reinicio19, hdmi.sh)

hdmi.sh empezó a las 17:38:13 y no llegó a «fin». WindowServer: spin del watchdog a las 17:39:44 y 17:40:21; pánico
«userspace watchdog timeout» a las 17:51. Informes crudos solo en el Mac (/Library/Logs/DiagnosticReports).

Pilas (spin 17:39, NVGA/NVGFB simbolizados con los binarios de build/reinicio19-usb):
- ws_main_thread: externalMethod de IOGraphics (cambio de modo del hotplug, gate del framebuffer tomado) -> IOAccelFamily2
  -> NVGADisplayPipe::displayModeWillChange +1166 -> IOAccelLegacyDisplayPipe::displayModeWillChange (finishTransactionQueue),
  durmiendo.
- thread call kernel-high: ps_run +5603 -> ps_pool -> nvgfb_memory_rm -> gate()->runAction: esperando el gate.
- thread call high: NVGFramebuffer::diagFire esperando el gate. CrGpuMain (Brave) y nvga_publish/a4_reap_detached: family lock.
Ciclo: WindowServer tiene el gate y espera a que ps_run le señale las transacciones; ps_run espera el gate. a8acc322d no
aparece. displayModeWillChange solo enviaba la señal si había transacciones pendientes o en cola.

Arreglo (sin instalar; NVGFB y NVGA compilan, pruebas host de NVGA pasan):
- nvgfb_memory_rm sin el gate: un cerrojo propio (fMemLock) que también toma el cierre del dispositivo.
- ps_pool no rellena el pool mientras dura un cambio de modo (mode_until).
- displayModeWillChange envía siempre la señal al pipe antes de la espera de la base.
Quedan con el gate desde ps_run: flip, cancel y forget. Con todas las transacciones ya DONE y la señal enviada, la espera de
la base no depende de que ps_run avance (sin símbolos de IOAccelFamily2 no está demostrado: hay que probarlo).

## Revisión 25-dic (sin instalar)
- performTransaction durante el cambio de modo (mode_until) despierta ya él mismo la espera de la familia: antes la dejaba
  a ps_run, que puede estar esperando el gate en flip/cancel/forget (el camino que quedaba abierto).
- EDID: una lectura malformada con bytes de identidad distintos se tomaba como «otro monitor» y cambiaba una pantalla buena
  por los modos de reserva de NVKMS (negro). Ahora «otro monitor» exige EDID válido, y una lectura malformada de la pantalla
  encendida con EDID bueno se deja como STALE (sigue presentando, se reintenta). Pruebas host NVGFB 547/547.
