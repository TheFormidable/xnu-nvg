# NVGMetal's fixed pipeline layouts, measured (pb41)

pb41 (13th K1, 05-dic 01:08Z, branch claude/nvgmetal-layout-oracle 01fac7d; `pb-gkey-run.sh --oracle pb41 60`, then
`--oracle-derive pb41` at e2d1231 on the Mac; derived.tar.xz sha256 e0ded882a6f2718e…): layout_oracle.c took the
layouts from nvg_device_compute_layout / nvg_device_graphics_layout (metal/core, eba69bd) and created the driver's own
SPIR-V pipelines on them under the air2nvvm hook (capture, LOWERDUMP), exporting every binary; nothing ran.

- `rules.txt`: derive_resolved.py --no-lower --c-rules over the 12 compiles: 741 (context, word) pairs, all explained,
  for models 0 (vertex), 4 (fragment) and 5 (compute). `#layout 5 0d2611a5200dfc98` (compute), `#layout 0` and
  `#layout 4 539be6755f7e8500` (graphics).
- `layout-compute.txt`: Lower's entries of the compute layout (compile 000-5, nvgl; every compute compile has the
  same lr_fp). `layout-vertex.txt` (007-0) and `layout-fragment.txt` (006-4): the graphics layout as each stage's
  compile got it.
- `states.txt`: each export's S3 state words that differ from nvg_s3's built-in ones (tools/s3_states.py).
  nvgl/nvgls/donor equal pb40c's (the table layout), so nvg_s3_state_compute_table serves table kernels here.
  otex, oimg and oheap show words that follow the resources a kernel uses (0x30, 0x34, 0x68, 0x2dc), one export each;
  nvg_shader refuses such kernels until a sweep (pb42) gives their rule. Graphics stages: 0x2dc = 5 where the stage
  loads through buffer device addresses, 0x5c = 1 in a fragment stage that writes a storage texture.
- On the CPU, nvglTable and nvglTableShared with these rules and layout-compute.txt compile to NVuc byte-identical to
  pb40's (the code pb40d ran 4096/4096 on the GPU).

- Correction (05-dic, nvgm-s3c T7/T8): pb41 had one storage texture (oimg, binding 482), so derive_resolved.py gave its
  offset words (model 5, desc 0x1, w29 and w42) as `const 288`, binding 482's slot, for every 480+n. Every write or
  read_write texture then read the descriptor of binding 482: get_width/get_height 0 and lost stores in T7, and with
  the header read of image.size (PR #99) a stale handle sent the constant cache to an unmapped address in T8 (Xid 31
  FAULT_PDE in GCC, after a 109). Both words are now `layout 14`, as the sampled textures (desc 0x30) of this layout
  and the storage textures of n9's model 5 (interpose/rules-n9.txt): 480 at c[0x3][0x280], 481 at 0x284, 482 still 0x288.

metal/frontal/compute-layout/{rules.txt, layout.txt} are rules.txt and layout-compute.txt.
