/*
 * Matriz de saturación del CSC en 16.16 (docs/reescritura/nvgfb_vibrance.md). C sin cabeceras propias.
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 TheFormidable
 */
static void nvgfb_vibrance_matrix(int vibrance, int m[3][3])
{
    static const long long luma[2] = { 13933, 46871 };   /* BT.709: R y G; B es lo que falta para 65536 */
    const long long one = 65536, amount = vibrance < -100 ? -100 : vibrance > 100 ? 100 : vibrance;
    const long long gain = one + amount * one / 100;
    for (int row = 0; row < 3; row++) {
        for (int col = 0; col < 2; col++)
            m[row][col] = (int)(luma[col] * (one - gain) / one + (row == col ? gain : 0));
        m[row][2] = (int)one - m[row][0] - m[row][1];   /* cada fila suma exactamente 1: el gris no cambia */
    }
}
