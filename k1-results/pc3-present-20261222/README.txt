PC3, reinicio18 (NVGGL with 95b5d324): gld_spy_probe 7200 1920x1080 big (2 min, 60 Hz), 7200/7200 good, 0 Xid.
60 lines "per frame over 120": present p50 3.56 ms (min 3.46, max 7.09); Apple's glBlitFramebuffer + glGetError
p50 1.06 ms (min 1.02, max 4.39); the rest (NVIDIA's side) p50 2.50 ms. Route: CPU copy, not IOSurface: the
1920x1080 present surface was refused at import (GL error 0x505, surface 333) and NVGGL fell back to the CPU copy.
