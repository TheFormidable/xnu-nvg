# Reescritura propia de lo copiado

Objetivo: que todo el código del repo sea nuestro. Reescribir no es retocar:
partir del código ajeno da una obra derivada.

## Papeles
- **Especifica**: puede leer lo copiado. No escribe el código nuevo.
- **Escribe**: no abre lo listado en `tools/reescritura/copiados.txt`, ni su
  historial, ni el repositorio de la referencia. Antes de empezar:
  `sh tools/reescritura/sala_limpia.sh`.

## Por fichero entero
Nada de reescrituras parciales: un fichero se reescribe completo y pierde el
aviso, o se queda como está con su aviso.

Solo se rehace lo copiado, no nuestro código. En un fichero mixto (después de
este release; ahora no se mueve nada): el trozo copiado pasa a su propio
fichero con el aviso, y ese fichero se reescribe entero.

## Antes de escribir un fichero (quien especifica)
1. Escribir la especificación antes de volver a mirar el código.
2. Entregar la especificación: qué hace, firmas que usa el resto del driver,
   entradas, salidas, errores, límites, hilos y cerrojos, y fuentes públicas
   (open-gpu-kernel-modules, documentación de Apple y Khronos). Con palabras
   propias: sin código, sin nombres internos ni comentarios ajenos.
3. Dejar pruebas de caja negra que **pasen con el código viejo**.

`docs/COMPORTAMIENTOS-REFERENCIA.md` no vale como especificación hasta que
quien especifica confirme que no lleva trozos de código ajeno.

## Sustituir (quien escribe)
1. Fichero nuevo, desde la especificación y las fuentes públicas (anotadas).
2. Pasan las mismas pruebas. Lo que solo se ve en la GPU queda marcado
   «sin validar» hasta el paquete.
3. `python3 tools/reescritura/similitud.py NUEVO REV:VIEJO` (no enseña el viejo).
   Si coincide de más, se revisa esas líneas; lo que impone una interfaz
   pública se anota.
4. Se sustituye y **en ese mismo commit** se quita el aviso de copyright, la
   entrada de `NOTICE` y la línea de `copiados.txt`, y se anota en
   `docs/PROCEDENCIA.md` (original, fecha, especificación).
5. Si un fichero no llega a tiempo, se queda el viejo con su aviso.

Rendimiento y estabilidad no pueden empeorar.

## Límite
Esto reduce el riesgo, no es una garantía legal: quien escribe es un modelo de
IA y no se puede demostrar que nunca viera la referencia al entrenarse.
Antes de publicar conviene que lo mire un abogado.

## Qué entra en este release (26-dic)
| Pieza | Juicio |
|---|---|
| `nvgfb_cursor_scale.h` | Entra: puro y con prueba (especificación lista) |
| `nvrm_audio_match.h`, fixtures `.ll` (entradas de prueba propias) | Entran si da tiempo: puros, comprobables sin GPU |
| `nvgfb_core.c`, `nvxnu_kpi_iokit.cpp`, `nvg_render_pass.inc`, `air2nvvm/src/common.h`, `nmhda.cpp`, `curve_math.h` | Demasiado arriesgado: grandes, en el arranque, la imagen, el audio o los shaders validados |
| `NVGMTLFrameGen.m`, `NVGMTLTile.m`, `imageblock.cpp`, `nvgfb_audio.inc`, parche 615, `nvg_as_curve_boxes.comp` | Después: solo se comprueban con la tarjeta |
