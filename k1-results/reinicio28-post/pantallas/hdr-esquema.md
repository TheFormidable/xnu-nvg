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
El driver de referencia usa temporizaciones gemelas de macOS, como nosotros.

## Actualización 25-dic (reinicio30): dónde nace la copia HDR10
Corrige lo de arriba: SupportsHDRMode SÍ lee IOFBTimingRange (+0xea, bit HDR10).

Leído (desensamblado de CoreDisplay `InstallTiming`, k1-results/reinicio30-post/hdr-panel/InstallTiming.txt):
- Si el rango tiene supportedDynamicRangeModes != 0, lee la clave `hdr-policy` (CFData) del diccionario de la pantalla (connect+0x70). Si el bit 0 del primer byte está puesto, registra "Disable HDR".
- Con ese bit, salta (+985/+992) la instalación de los formatos con dynamicRange=2: la copia HDR10. Los formatos SDR se instalan igual.
- Sin el bit, la copia se crea si connect+0x200==1 y connect+0x1e4&4 (EDID con bloque HDR).
- SupportsHDRMode no lee `hdr-policy`.

Interpretado (sin probar): connect+0x70 incluye las claves de /Library/Displays/Contents/Resources/Overrides (de ahí salen mdes/trng/tspc).

Propuesta para reinicio31: (1) devolver kIORangeDynamicRangeHDR10 a IOFBTimingRange; (2) override del monitor con `hdr-policy` = <data>AQ==</data>. Así no hay copia de macOS y los modos 0x1000+n del driver sirven de gemelos HDR10.
Ids del monitor: "DisplayProductID" = 12501 "DisplayVendorID" = 13929 
Prueba: `hdr.sh ver` admite HDR, Pantallas carga y muestra el interruptor, sin "_defaultMode is nil", y "hdr-policy = 0x1" en log show de CoreDisplay.
Riesgo: si el override no se lee, vuelve el cuelgue de Pantallas (imagen normal); se deshace volviendo al paquete anterior.
Sin reiniciar no se puede probar: el bit del rango está en el kext.
No mirado: regla completa del predeterminado (no hace falta si no hay copia) ni si macOS acepta los 0x1000+n como gemelos.
