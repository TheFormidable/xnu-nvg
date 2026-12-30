# Curvas en trazado de rayos

Escrita desde nuestros llamadores (`nvg_rt.c`, `nvg_rt.h`, `lower_rt.cpp`) y la documentación pública de Metal
(`MTLAccelerationStructureCurveGeometryDescriptor`), sin abrir la implementación anterior.

## Piezas
- `metal/core/nvg_as_curve_boxes.comp`: una caja (6 float: mín, máx; 24 bytes) por segmento, en `boxes + 24·i`.
  Constantes `{points, radii, indices, boxes; point_stride, radius_stride, flags, count}`, grupo local 64. En curvas
  con movimiento, una caja que cubre todos los fotogramas.
- `shader/nvvm_graphics/air2nvvm/mathlib/curve_rt.c`: `__nvg_curve(as, flags, instance, geometry, primitive,
  origen, dirección, tmin, tmax, time, *t, *u)` → 0 no es curva, 1 toca en `*t` con parámetro `*u`, 2 es curva y no toca.
  Tabla: `u64` en `as-256` (una entrada de 8 bytes por instancia, los 4 bits bajos son opciones) → tabla de
  `struct nvg_as_curve_entry` por geometría. Curva: `flags != 0` y, si lleva MOTION, también MOTION_CURVES.
- `metal/shader/curves/curve_math.h`: la geometría, C puro, compartida con la prueba de CPU.

## Geometría (Metal)
- Palabra de flags: `NVG_AS_CURVE_FLAGS` (`nvg_rt.h`). Base 0 B-spline, 1 Catmull-Rom, 2 lineal, 3 Bézier; 2 a 4
  puntos por segmento; el radio sigue la misma base. `indices[i]` es el primer punto del segmento i.
- Redonda: superficie barrida por una esfera de radio variable. Plana: cinta que mira al rayo.
- Remates (ninguno, disco, esfera) solo en los extremos de la curva: un extremo es interior si el segmento vecino
  empieza donde le toca (1 punto más allá; en Bézier, puntos-1).
- Solo cuentan entradas del rayo en la superficie, con `tmin < t < tmax`; dirección sin normalizar.
- Movimiento: 16 bytes antes de `points` hay `{float inicio, fin; u32 fotogramas, bytes}`; interpolación lineal;
  fuera del intervalo desaparece si el borde lo pide y si no se fija al extremo.

## Pruebas
`metal/shader/curves/curve_model_test.c` compara con un oráculo de fuerza bruta. En la tarjeta: sondas `nvgmetal_rt`,
`nvgmetal_motion` y `test_rt`.
