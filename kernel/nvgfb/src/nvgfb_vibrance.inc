/* Saturation matrix for the vibrance setting (docs/reescritura/nvgfb_vibrance.md).
 * Derived from nullmoth/nvidia-macos-driver kexts/NVRMFB/fb/nvrm-fb-safety.h; moved here unchanged to be rewritten whole.
 * Copyright (C) 2026 NullMoth Systems and contributors. SPDX-License-Identifier: GPL-3.0-only */
static void nvgfb_vibrance_matrix(int vibrance, int m[3][3])
{
    if (vibrance < -100) vibrance = -100;
    if (vibrance > 100) vibrance = 100;
    static const long long w[3] = { 13933, 46871, 4732 };    // 0.2126, 0.7152, 0.0722 in 16.16 (sum 65536)
    const long long gain = 65536 + (long long)vibrance * 65536 / 100;   // 1 + v/100
    for (int r = 0; r < 3; r++) {
        long long sum = 0;
        for (int c = 0; c < 3; c++) {
            long long v = w[c] * (65536 - gain) / 65536 + (r == c ? gain : 0);
            if (c < 2) { m[r][c] = (int)v; sum += v; }
        }
        m[r][2] = (int)(65536 - sum);
    }
}
