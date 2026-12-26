# Reescritura propia de lo copiado

Objetivo: que todo el código del repo sea nuestro. Reescribir no es retocar:
partir del código ajeno da una obra derivada.

## Papeles
- **Especifica**: puede leer lo copiado. No escribe el código nuevo.
- **Escribe**: no abre lo listado en `tools/reescritura/copiados.txt`, ni su
  historial, ni el repositorio de la referencia. Antes de empezar:
  `sh tools/reescritura/sala_limpia.sh`.

## Antes de escribir una pieza (quien especifica)
1. Si lo copiado es un trozo de un fichero nuestro, moverlo solo (sin cambiar
   nada) a su propio fichero, y comprobar que el resultado compilado no cambia.
2. Entregar la especificación: qué hace, firmas que usa el resto del driver,
   entradas, salidas, errores, límites, hilos y cerrojos, y fuentes públicas
   (open-gpu-kernel-modules, documentación de Apple y Khronos). Con palabras
   propias: sin código, sin nombres internos ni comentarios ajenos.
3. Dejar pruebas de caja negra que **pasen con el código viejo**.

## Sustituir (quien escribe)
1. Fichero nuevo, desde la especificación y las fuentes públicas (anotadas).
2. Pasan las mismas pruebas. Lo que solo se ve en la GPU queda marcado
   «sin validar» hasta el paquete.
3. `python3 tools/reescritura/similitud.py NUEVO REV:VIEJO` (no enseña el viejo).
   Si coincide de más, se revisa esas líneas; lo que impone una interfaz
   pública se anota.
4. Se sustituye y **en ese mismo commit** se quita el aviso de copyright, la
   entrada de `NOTICE` y la línea de `copiados.txt`.
5. Si una pieza no llega a tiempo, se queda la vieja con su aviso.

Rendimiento y estabilidad no pueden empeorar.

## Límite
Esto reduce el riesgo, no es una garantía legal: quien escribe es un modelo de
IA y no se puede demostrar que nunca viera la referencia al entrenarse.
Antes de publicar conviene que lo mire un abogado.
