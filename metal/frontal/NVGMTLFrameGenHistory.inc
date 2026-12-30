/*
 * Con qué fotogramas se alimenta la historia de NGX (docs/reescritura/NVGMTLFrameGenHistory.md). Se incluye dentro de la
 * @implementation de NVGMTLFrameInterpolator.
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 TheFormidable
 */
- (void)nvgEvaluate:(NVGMTLCommandBuffer *)cb args:(struct nvg_ngx_fg_args)a
{
    const BOOL first = _index == 1;   /* solo el primer interpolado del par mueve la historia */
    BOOL reset = first && _reset;     /* corte de escena */

    if (first && !_reset) {
        if (_prevColorTexture) {
            /* NGX ya la tiene si fue el color de la llamada anterior; si no, va por delante */
            if (!_haveHistory || _prevColorTexture != _lastColor) {
                if ([self evaluate:cb args:a color:_prevColorTexture reset:!_haveHistory]) {
                    _haveHistory = NO;
                    return;
                }
            }
        } else if (!_haveHistory) {
            reset = YES;
        }
    }
    if ([self evaluate:cb args:a color:_colorTexture reset:reset]) {   /* el command buffer ya lleva el error */
        _haveHistory = NO;
        return;
    }
    _haveHistory = YES;
    _lastColor = _colorTexture;
    _reset = NO;
}
