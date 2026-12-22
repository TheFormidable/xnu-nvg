texatomic (tools/tanda/sondas/texatomic.{m,metal}, texatomic_direct.metal), 22-dic, RTX 5050, NVGMetal frontal of
78c7c634 (tip, 8f6c0125 included) in a test bundle loaded by path, not installed. 0 Xid (kernel NVRM) in every run.
4096 threads atomic_fetch_add(1) over the 16 texels of a 4x4 R32Uint read_write texture (256 adds per texel), the
texels read back by a second kernel (t.read), returned values checked to be 0..255 once per texel.
  direct [[texture(0)]]: FAIL  texels all 0, returned values: threads 0 and 16 (texel 0) got 4 and 19, the rest 0
  argument buffer:       FAIL  the same (texels all 0, only texel 0's threads get non-zero values: 55, 65)
The argument-buffer path behaves as the direct one: texture atomics themselves are wrong on the GPU, not 8f6c0125's
heap routing. The first run read the texels with getBytes after a blit synchronize and got host garbage (pointer-like
values): that readback was replaced by the texread kernel.
