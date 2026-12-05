# compute-layout: the resolved words of NVGMetal's compute pipeline layout

`rules.txt` and `layout.txt` are copies of `research/nvvm_graphics/pb/payload/nvgl/` (AIR -> NVVM thread, commit
31fd8f1), measured on the RTX 5050 in the 13th K1 boot (round 1: 4096/4096 with and without the hook, 0 Xid) for the
layout nvg-core makes (set 0 binding 640 dynamic uniform buffer, 48 bytes of push; fingerprint 6fc0f39f6161cb8a).
Any other layout is refused. `build_macos.sh` puts this directory in the bundle as `Resources/compute-layout`; the
device hands it to `nvg_shader_set_compute_layout`.

Not validated end to end until round 2 (`--nvgl2`: kernels through `nvg_shader_compute_pipeline`) gives 4096/4096.
If nvg-core's compute layout changes, these files must be measured again.
