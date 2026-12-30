#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Turns the original headers into declaration-only ones, so their C tests link against the Blood code."""
import re, sys, pathlib

src, out, names = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2]), sys.argv[3:]
FN = re.compile(r'^static inline ([^\n{]*?\b(\w+)\([^{]*?\))\s*\{(?:[^\n]*\}\n|.*?^\}\n)', re.M | re.S)
INTERNAL = {'nvg_fps_number', 'nvg_fps_exempt', 'nvg_u32_cmp', 'nvg_frames_field', 'nvg_surface_plane_bytes', 'nvg_surface_plane_valid'}
for name in names:
    text = (src / name).read_text()
    (out / name).write_text(FN.sub(lambda m: '' if m[2] in INTERNAL else m[1] + ';\n', text))
