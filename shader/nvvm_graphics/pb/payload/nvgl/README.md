# NVGMetal's compute layout: resolved record words (pb40)

Measured on the RTX 5050 (13th K1 boot, 2026-12-05, `pb-gkey-run.sh --nvgl pb40 60` at 9684515: c1 under the air2nvvm
hook and c2 without it, nvgl.comp and nvgls.comp from SPIR-V, 4096/4096 each, 0 Xid, WindowServer unchanged).

- `layout.txt`: Lower's descriptor layout entries for that layout (hook-c1/001-5-main.lower.txt; 000's is identical):
  set 0, count 641, one entry at binding 640. Fingerprint 6fc0f39f6161cb8a (`lr_fp`).
- `rules.txt`: `shader/nvvm_graphics/tools/derive_resolved.py --no-lower hook-c1 hook-c1 x.json --c-rules rules.txt`: 156 (context, word)
  pairs, all explained, from nvgls (table, the 12 push words, threadgroup memory; 000 has no lower.glvc, so the rules
  come from 001 alone). They hold for this fingerprint only: layout_resolve.h refuses any other layout.

On the CPU, nvg_shader_set_compute_layout(rules.txt, layout.txt) gives fixtures/metal-src/nvgl.ll's kernels the same
memory shape as the driver's nvgls: the table from c[0x2][0x0..0x10] (the dynamic uniform buffer's bank), the thread
base from c[0x0][0x2c], LDG/STG through the table's addresses, STS/BAR/LDS. Round 2 (`--nvgl2`) runs them on the GPU.
NVGMetal's device reads the same two files from its bundle (metal/frontal/compute-layout/ on claude/nvgmetal-m3).
