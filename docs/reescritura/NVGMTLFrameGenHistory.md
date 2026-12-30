# metal/frontal/NVGMTLFrameGenHistory.inc

Método `- (void)nvgEvaluate:(NVGMTLCommandBuffer *)cb args:(struct nvg_ngx_fg_args)a` del interpolador de fotogramas
(`NVGMTLFrameGen.m`), incluido dentro de su `@implementation`. Último paso de `encodeToCommandBuffer:`; decide con qué
fotogramas se alimenta la historia de NGX mediante `[self evaluate:args:color:reset:]` (0 = bien).

- Solo con `_index == 1` (primer interpolado del par); con otro índice se evalúa el color actual sin reinicio.
- Con índice 1 y `_reset` (corte de escena): solo el color actual, con reinicio.
- Sin corte, si hay `_prevColorTexture` y NGX no la tiene (sin historia, o no es la misma textura que el
  `_colorTexture` de la llamada anterior, `_lastColor`): primero se evalúa la anterior, con reinicio solo si no había
  historia; después el color actual sin reinicio.
- Sin corte, sin anterior y sin historia: el color actual con reinicio.
- Si cualquier evaluación falla: `_haveHistory = NO` y termina (el command buffer ya lleva el error).
- Si va bien: `_haveHistory = YES`, `_lastColor = _colorTexture`, `_reset = NO`.

Prueba: sonda `metal/frontal/tools/nvgmetal_mfx.m` (en tarjeta); en CPU solo compila.
