texatomic (tools/tanda/sondas/texatomic.{m,metal}, texatomic_direct.metal), 22-dic, RTX 5050, NVGMetal frontal of
78c7c634 (tip, 8f6c0125 included) in a test bundle loaded by path, not installed. 0 Xid (kernel NVRM) in every run.
4096 threads atomic_fetch_add(1) over the 16 texels of a 4x4 R32Uint read_write texture (256 adds per texel), the
texels read back by a second kernel (t.read), returned values checked to be 0..255 once per texel.
  direct [[texture(0)]]: FAIL  texels all 0, returned values: threads 0 and 16 (texel 0) got 4 and 19, the rest 0
  argument buffer:       FAIL  the same (texels all 0, only texel 0's threads get non-zero values: 55, 65)
The argument-buffer path behaves as the direct one: texture atomics themselves are wrong on the GPU, not 8f6c0125's
heap routing. The first run read the texels with getBytes after a blit synchronize and got host garbage (pointer-like
values): that readback was replaced by the texread kernel.

CORRECTION (same day): the two FAILs above are not texture atomics failing. newTextureWithDescriptor returned nil for any
usage with MTLTextureUsageShaderAtomic (nvg_rules.c answered PENDING "atomic lowering not integrated", left from before
air2nvvm lowered them), so the probe ran on a nil texture. texatomic.m now stops on a nil texture.
With the rule fixed (R32Uint and R32Sint accepted), frontal of the tip + this change, bundle by path, 0 Xid:
  texatomic direct and argument buffer: PASS (all 16 texels 256, every returned value 0..255 once per texel)
  texatom1 (one thread, one op per step, every texel read back): 2d 4x4 managed/private/shared, 2d 64x64, 1d 16: PASS;
           write control PASS; texture_buffer: texture refused (atomics on texture buffers not supported, nvg_texture.c)
Full log: texatom1.txt.
