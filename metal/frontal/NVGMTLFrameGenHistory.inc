/* NGX history priming of the frame interpolator (docs/reescritura/NVGMTLFrameGenHistory.md).
 * Derived from nullmoth/nvidia-macos-driver plugin/NVMTLMetalFXDLSS.m; moved here unchanged to be rewritten whole.
 * Copyright (C) 2026 NullMoth Systems and contributors. SPDX-License-Identifier: GPL-3.0-only */
- (void)nvgEvaluate:(NVGMTLCommandBuffer *)cb args:(struct nvg_ngx_fg_args)a
{
    int rc = 0;
    /* Prime NGX's history with the previous real frame when it has not already seen it as the last encode's colour. */
    BOOL reset = _reset;   /* a scene cut: the current frame alone starts the history */
    if (_index == 1) {
        if (!reset && _prevColorTexture && (!_haveHistory || (id)_prevColorTexture != (id)_lastColor))
            rc = [self evaluate:cb args:a color:_prevColorTexture reset:!_haveHistory];
        else if (!reset && !_haveHistory) reset = YES;   /* no previous frame at all */
    } else reset = NO;
    if (!rc) rc = [self evaluate:cb args:a color:_colorTexture reset:reset];
    if (rc) { _haveHistory = NO; return; }   /* the command buffer carries the error */
    _haveHistory = YES; _lastColor = _colorTexture; _reset = NO;
}
