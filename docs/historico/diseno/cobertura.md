# Cobertura de air2nvvm sobre los metallibs de los juegos

> **Histórico** (archivado el 24-dic-2026, antes en `metal/docs/juegos/datos/cobertura.md`). Refleja el diseño o las mediciones de su fecha; no describe el driver actual. Estado vigente: [README](../../../README.md) y [PENDIENTES](../../../docs/PENDIENTES.md).

371 funciones en 370 bibliotecas distintas. Orden: `air2nvvm <lib> --entry <f> --classify --link-auto --fc-default -o /dev/null`.

| juego | etapa | clase | funciones |
|---|---|---|---|
| angry | fragment | metadata | 26 |
| angry | fragment | traducida | 1 |
| angry | vertex | traducida | 20 |
| asphalt | fragment | traducida | 161 |
| asphalt | vertex | traducida | 163 |

| juego | clase | motivo | funciones |
|---|---|---|---|
| angry | metadata | expected integer metadata | 26 |
| angry | traducida | — | 21 |
| asphalt | traducida | — | 324 |

| juego | intrínseco air.* (funciones traducidas que lo usan) | funciones |
|---|---|---|
| angry | air.fma.v4f32 | 19 |
| angry | air.fma.v2f32 | 12 |
| angry | air.fma.f32 | 5 |
| angry | air.dot.v3f32 | 4 |
| angry | air.fast_fmin.f32 | 4 |
| angry | air.fast_rsqrt.f32 | 4 |
| angry | air.fma.v3f32 | 4 |
| angry | air.fast_fabs.v2f32 | 3 |
| angry | air.fast_fmax.v4f32 | 3 |
| angry | air.fast_fmin.v4f32 | 3 |
| angry | air.fast_sqrt.f32 | 3 |
| angry | air.dot.v2f32 | 2 |
| angry | air.dot.v4f32 | 2 |
| angry | air.fast_fabs.f32 | 2 |
| angry | air.fast_fmax.f32 | 2 |
| angry | air.fast_fmax.v2f32 | 2 |
| angry | air.convert.f.f32.s.i32 | 1 |
| angry | air.fast_clamp.v4f32 | 1 |
| angry | air.fast_exp2.v3f32 | 1 |
| angry | air.fast_floor.f32 | 1 |
| angry | air.fast_fmax.v3f32 | 1 |
| angry | air.fast_log2.v3f32 | 1 |
| asphalt | air.convert.f.v4f16.f.v4f32 | 163 |
| asphalt | air.sample_texture_2d.v4f32 | 156 |
| asphalt | air.convert.f.v3f16.f.v3f32 | 122 |
| asphalt | air.dot.v3f32 | 99 |
| asphalt | air.fast_rsqrt.f32 | 84 |
| asphalt | air.mix.v3f16 | 76 |
| asphalt | air.fast_clamp.f32 | 75 |
| asphalt | air.dot.v3f16 | 55 |
| asphalt | air.fast_pow.f32 | 43 |
| asphalt | air.fast_fmax.f32 | 36 |
| asphalt | air.rsqrt.f16 | 33 |
| asphalt | air.convert.f.v2f32.f.v2f16 | 30 |
| asphalt | air.fmax.f16 | 29 |
| asphalt | air.dot.v4f32 | 26 |
| asphalt | air.mix.v4f16 | 26 |
| asphalt | air.convert.f.v2f16.f.v2f32 | 25 |
| asphalt | air.fmin.f16 | 24 |
| asphalt | air.pow.f16 | 23 |
| asphalt | air.fast_fract.v2f32 | 22 |
| asphalt | air.fast_fabs.f32 | 17 |
| asphalt | air.fast_fmin.f32 | 8 |
| asphalt | air.fast_fract.f32 | 8 |
| asphalt | air.clamp.f16 | 7 |
| asphalt | air.fmin.v4f16 | 7 |
| asphalt | air.fast_floor.f32 | 6 |
| asphalt | air.convert.f.v3f32.f.v3f16 | 5 |
| asphalt | air.dot.v2f32 | 5 |
| asphalt | air.fast_sin.f32 | 4 |
| asphalt | air.fast_sqrt.f32 | 4 |
| asphalt | air.convert.f.f32.u.i1 | 3 |
| asphalt | air.fast_cos.f32 | 3 |
| asphalt | air.fast_cos.v3f32 | 3 |
| asphalt | air.fast_sin.v3f32 | 3 |
| asphalt | air.mix.f32 | 3 |
| asphalt | air.mix.v2f32 | 3 |
| asphalt | air.fast_fmod.f32 | 2 |
| asphalt | air.fast_fmod.v2f32 | 2 |
| asphalt | air.sample_texture_cube.v4f32 | 2 |
| asphalt | air.sqrt.f16 | 2 |
| asphalt | air.clamp.v3f16 | 1 |
| asphalt | air.clamp.v4f16 | 1 |
| asphalt | air.cos.f16 | 1 |
| asphalt | air.discard_fragment | 1 |
| asphalt | air.fabs.f16 | 1 |
| asphalt | air.fabs.v4f16 | 1 |
| asphalt | air.fast_fmax.v2f32 | 1 |
| asphalt | air.fast_fmin.v2f32 | 1 |
| asphalt | air.fast_fmin.v3f32 | 1 |
| asphalt | air.fast_fmod.v3f32 | 1 |
| asphalt | air.floor.f16 | 1 |
| asphalt | air.mix.f16 | 1 |
| asphalt | air.mix.v3f32 | 1 |
| asphalt | air.sin.f16 | 1 |
