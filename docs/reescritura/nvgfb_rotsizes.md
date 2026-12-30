# kernel/nvgfb/src/nvgfb_rotsizes.inc

`static bool nvgfb_rot_sizes(IORegistryEntry *disp, unsigned xform, UInt32 w, UInt32 h, bool *ours)`: con los ejes
intercambiados ofrece el raster nativo como resolución escalada del monitor, para que CoreDisplay lo gire. Lo llama
`publishRotatedSizes` (`nvgfb_modes.inc`), que conserva y suelta `disp`.

- «Se quiere» si `xform` tiene el bit 0 y `w` y `h` no son 0.
- Lee `IODisplayAttributes` de `disp`. Si no es un diccionario: devuelve falso.
- Si no se quiere y no hay `scale-resolutions` o no lo puso el driver (`!*ours`): no toca nada, devuelve cierto.
- Si no, trabaja sobre una copia del diccionario (las demás claves se conservan): sin querer, quita
  `scale-resolutions`; queriendo, la pone como un array con un solo `OSData` de cinco UInt32 big-endian
  `{w, h, 3, 0, kDisplayModeValidForMirroringFlag}` (el formato de `scale-resolutions` de un override de pantalla).
- Guarda la copia en `disp`, `*ours = se quiere`, registra una línea con `FBLOG` y devuelve cierto.
- Si falla una reserva: falso, sin cambios. Libera todo lo que copie o cree.

Prueba: `host/test_rotsizes.cpp`.
