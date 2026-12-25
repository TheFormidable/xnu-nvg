# HDR sin temporización gemela (24H241, desensamblado de CoreDisplay con lldb en proceso propio; solo lectura)

## Qué decide SupportsHDRMode (LEÍDO en `CoreDisplay::Display::SupportsHDRMode`)
SkyLight `_XDisplaySupportsHDRMode` -> CoreDisplay. Devuelve sí cuando:
1. no está marcada la salida temprana (bit 0x80 en +0x64 del objeto) ni las dos banderas del conector (+0xea bit 2; +0x200/+0x1e4);
2. `FindIOModeIDForIODynamicRange(conexión, modo actual, 2)` halla un modo con **otro** IODisplayModeID, mismo tiempo que el
   actual y `dynamicRange == 2` (HDR10). Recorre `IOFBGetDisplayModes` (todos, también los del driver) y pide
   `IOFBGetDisplayModeTimingInformation` a cada uno. Sin ese segundo modo: no hay HDR.
No mira propiedades IOFB ni EDID en esta función. Hace falta un modo gemelo; no que venga de IOFBTimingRange.

## Predeterminado (`IOFBBuildModeList`; lectura parcial, INTERPRETACIÓN)
El bucle que elige solo acepta candidatos con el campo +0x28 de su descripción negativo (bit 0x80000000, ids de
temporizaciones de macOS) y flags&0x1e83==3; prefiere Native, luego Default, refresco y el bit 0x40.
Encaja con lo observado: con HDR el Default acaba en 0x80003000 (copia HDR10, Native) y no en el modo 1.
No comprobado: el «+1» del IOGraphicsLib abierto, ni si lee «tinf»/appleTimingID de Overrides.
AMD: las cadenas de HDR no aparecen en los binarios de /System/Library/Extensions (nada que comparar).

## Candidato para reinicio29 (SIN PROBAR)
1. Con `nvgfbhdr=1` no anunciar HDR10 en `IOFBTimingRange`: macOS no crea temporizaciones HDR10 y el modo 1 queda
   Default como en el arranque sin hdr (donde Pantallas carga).
2. El driver lista sus propios modos HDR10 (ids sin bit alto, p. ej. 0x1000+n): mismo tiempo que el simple y
   `getTimingInfoForDisplayMode` con `dynamicRange = HDR10`; `setDisplayMode` de uno de ellos enciende HDR.
   Eso cumple el punto 2 de SupportsHDRMode sin competir por el predeterminado.
Prueba tras reiniciar (solo lectura): `tools/pruebas/hdr.sh ver` no dice «NO admite HDR»; sin «_defaultMode is nil»;
CoreGraphics lista el modo 1 con 0x4. Luego hdr.sh: registro sin «refused».
Riesgo: que CoreDisplay no acepte el gemelo por algún campo del tiempo; entonces se pierde HDR, no la imagen.
Referencia 9b26f25: usa temporizaciones gemelas de macOS, como nosotros.
