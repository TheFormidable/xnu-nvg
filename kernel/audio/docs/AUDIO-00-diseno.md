# NVGAudio: audio HDMI / DisplayPort (diseño y estado)

> **Nota (22-dic-2026):** Isaac probó el sonido por HDMI el 22-dic y **no funciona**. El puerto y el ELD sí se publican; se está arreglando. El estado actual está en el [README](../../../README.md) y lo que falta en [PENDIENTES](../../../docs/PENDIENTES.md).

**Estado:** código y pruebas de host. **Nada de esto está validado en el Mac ni en K1** (sin monitor con altavoces probado, sin
leer pines HDA). Fecha: 2026-12-10. Base: `claude/nvga-24H241`. Licencia: Apache-2.0, escrito desde las especificaciones
públicas (VESA E-EDID, CTA-861, ELD de Intel HDA); no se copió código de la referencia la referencia (PolyForm NC) ni GPL.

## 1. Cómo llega el audio a un monitor en una GPU NVIDIA

- La tarjeta expone **dos funciones PCI**: la 0 (pantalla, la que reclama NVGRM) y la 1 (clase 0x0403, controlador HD Audio).
  Con el RM y NVKMS oficiales el hardware se programa solo: NVKMS/RM escriben el ELD y el estado de audio de cada conector
  (`NV0073_CTRL_CMD_DFP_SET_ELD_AUDIO_CAPS`); no hay registro que escribir desde XNU.
- macOS toca la función 1 con su propio `AppleHDAController` (no es nuestro). Lo que sí falta de nuestro lado y estaba sin
  hacer: (a) el RM pide al SO despertar esa función antes de tocar el audio (`nv_audio_dynamic_power`, que en NVGRM era un
  `(void)nv`); (b) saber, por conector, si el monitor admite audio y qué ELD debe verse en el pin; (c) publicarlo para
  diagnosticar en K1.

## 2. Qué hay (tres piezas)

| pieza | dónde | qué hace |
|---|---|---|
| núcleo `nvgau` | `kernel/audio/` (C, sin IOKit) | EDID → capacidades de audio (SAD, altavoces, VSDB HDMI, latencia, nombre); construye el ELD v2 baseline; tabla de puertos por conector con cambios (`ADDED/REMOVED/ELD/AUDIO_ON/OFF`); estado de pin HDA (verbo F09h); política de PM de la función de audio y PMCSR sin borrar PME_Status. 59 comprobaciones de host con ASan/UBSan |
| NVGFramebuffer | `NVGFramebuffer.cpp::publishAudio()` | tras cada enumeración (apertura y hotplug estable) alimenta el núcleo con el EDID que NVKMS leyó y publica `nvg-audio` (`0x3:HDMI:audio eld=36 sad=2 name=MSI MP242L;0x4:DP:off`) y `nvg-audio-ports`. Solo HDMI y DP; no llama a KAPI ni escribe hardware |
| NVGRM | `nvxnu_platform.c::nv_audio_dynamic_power` | busca la función 1 junto a la GPU (mismo dominio/bus/slot), exige vendor 0x10de y clase 0x040300, y si PMCSR dice D3hot la pasa a D0 con los 10 ms de la especificación PCI-PM. Nunca la duerme (eso es del driver HDA del SO). Probado en la suite de conformidad con una función 1 de prueba |

## 3. Reglas de decisión (todas en pruebas)

- **Audio posible**: DP con descriptores de audio o bandera de audio básico; HDMI además con el bloque VSDB HDMI. Un monitor
  DVI en un puerto HDMI **no** recibe audio (como en la especificación HDMI).
- **Solo audio básico** (bandera CTA byte 3 bit 6, sin SAD): se añade el descriptor que esa bandera garantiza, LPCM 2 canales
  32/44,1/48 kHz 16/20/24 bits.
- Un EDID malo (firma, checksum) deja el audio apagado y lo informa; nunca conserva un ELD viejo. Extensión CTA con checksum
  malo se ignora. Un bloque de datos que se sale de la colección corta el recorrido sin leer fuera.
- Latencia de audio HDMI → `Audio_Synch_Delay` (unidades de 2 ms). HDCP del ELD siempre 0 (el EDID no lo dice).
- El `Port_ID` del ELD es el identificador de conector que da NVGFB (no se afirma que coincida con el del RM).

## 4. Lo que NO hace y qué falta (K1 con monitor/altavoz)

1. No lee los pines de la función 1: la comparación ELD publicado ↔ ELD del pin necesita acceso al controlador HDA, que posee
   `AppleHDAController`. `nvgau_pin_state` y `nvgau_eld_check` están listos para una sonda de lectura en K1.
2. No mapea conector → pin HDA (en Linux depende del OR/SOR del conector). Sin dato en esta rama; hasta verlo en K1 no se afirma.
3. No hay volumen de audio de pantalla ni DDC/CI (I2C del KAPI llega después, ver NVGFB-00 §2.3).
4. Orden de K1 sugerido (una sola vez): arrancar con HDMI y DP conectados y un monitor con altavoces; `ioreg -r -c NVGFramebuffer`
   (`nvg-audio`), `ioreg -c AppleHDAController`, y probar sonido por cada salida; anotar si el despertar de la función 1
   (crumb `audio-wake`) llegó a verse.

## 5. Medido en Sequoia 24H241 (21-dic, RTX 5050 + MSI MP242L por HDMI)

- `nvg-audio` = `HDMI:audio eld=36 sad=1`: nuestro lado detecta el audio del monitor. macOS no muestra salida HDMI.
- La función `10de:22ec` queda sin driver: la tabla de `AppleHDAController` solo trae NVIDIA Kepler. `SimpleHDA.kext`
  está en OpenCore con `MinKernel` 25, así que en Sequoia no carga. Esto corrige el punto 1 (`AppleHDAController` solo no basta).
- Arreglo como la referencia: `kernel/audio/nmhda` (NMHDA, GPL-3.0) y `nvgfb_audio.inc` en NVGFramebuffer (asocia
  pantalla y pin HDA con `audio-codec-info`/`port-number`; sin NMHDA cargado no hace nada). **Sin probar en la GPU.**
