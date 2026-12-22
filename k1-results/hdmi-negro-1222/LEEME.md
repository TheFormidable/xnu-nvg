# HDMI negro tras reconectar (22-dic 14:17–14:28, reinicio18)

Registros crudos (log, ioreg, displays) solo en el Mac, sin subir.

- 14:17:56 desconexión (changed 0x8, debounce 2 s); 14:17:58 confirmada (connector 0 gone).
- 14:18:20 reconexión: `connector 1 HDMI connected 1 changes 0x1 (malformed EDID)`. NVKMS solo validó sus modos de reserva
  (640x480, 800x600, 1024x768): lit 1024x768@60 y luego 800x600@60.3, flipResult 0, vblanks corriendo. La sonda de NVGFB lee
  0x00000000 (búfer recién asignado). El monitor mostraba negro, no «sin señal».
- 14:18:22–14:18:52: `hotplug: changed 0x10` (STALE) cada 5 s: las lecturas siguientes traían otra lista de modos, pero la guarda
  conservaba la vieja. Tras 3 reintentos, `delay 0 ms (event only)`: NVGFB dejó de mirar.
- 14:21 dormir/despertar la pantalla: DPMS off/on ok, sin relectura de EDID ni modeset.
- Isaac apagó y encendió el monitor: volvió la imagen a 800x600. NVGFB no registró ningún hotplug.
- 14:28:14 cambio a 1024x768 por software (modos.c): WindowServer lo pide y no se aplica.
- 0 Xid y 0 rechazos de RM. Coincidió con la sonda de latencias (14:18:01–14:19:35), que solo encola trabajos vacíos.
- La reconexión buena (hdmi-replug-1222, 00:02) dio `changes 0x9 (ok)` y modeset 1920x1080@99,65.

Arreglo (kernel/nvgfb, entra en el próximo reinicio; pruebas en el host 545/545; el kext compila; sin instalar):
- `nvgfb_edid_valid`: comprueba cabecera, nº de extensiones y suma de cada bloque, como `nvrmEdidValid` de la referencia.
- Un EDID válido que sustituye a uno malformado en el puerto activo se toma con sus modos y la cabeza se enciende de nuevo
  (el mismo camino que cuando hay otro monitor en el puerto).
- Tras los reintentos rápidos se sigue sondeando cada 30 s.
- Mientras el EDID activo sea malformado, se relee cada 2 s, hasta 15 veces. Se publica en ioreg (NVGFBEDID, NVGFBEDIDValid).
