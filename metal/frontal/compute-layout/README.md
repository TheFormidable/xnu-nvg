# compute-layout: the resolved words of NVGMetal's compute pipeline layout

This directory holds `rules.txt` and `layout.txt` from the AIR -> NVVM thread's GPU measurement of the layout nvg-core
makes. `build_macos.sh` puts it in the bundle as `Resources/compute-layout`; the device hands it to
`nvg_shader_set_compute_layout`. Without both files NVGMetal refuses compute pipelines (the device says
"compute layout NOT measured"), and one file without the other refuses the device.

**Measured (pb41, 05-dic 01:08Z, 13th K1):** `rules.txt` and `layout.txt` here are
research/nvvm_graphics/pb/payload/nvgmetal/rules.txt and layout-compute.txt (provenance in that README): the fixed
compute layout of metal/core/nvg_device.h (eba69bd), lr_fp 0d2611a5200dfc98, 741 rules for models 0, 4 and 5. With
them nvg_shader compiles and builds the S3 state of kernels that use the address table, push constants and
threadgroup memory (nvglTable's NVuc equals the one pb40d ran 4096/4096 on the GPU). Kernels with textures, samplers,
storage textures or the heap are refused by nvg_shader_compute_pipeline until their state words are measured (pb42).
The rules are tied to the layout's fingerprint: any change to nvg_device's layouts needs a new pb41 round.

The layouts (metal/core/nvg_device.h):
- compute: set 0 (every band: 32+n SAMPLED_IMAGE n<128, 160+n SAMPLER n<32, 480+n STORAGE_IMAGE n<128,
  640 UNIFORM_BUFFER_DYNAMIC; stage COMPUTE, no flags), set 1 empty, set 2 heap; push 48 bytes COMPUTE
- graphics: set 0 vertex, set 1 fragment (the same bands with stage VERTEX / FRAGMENT), set 2 heap; push 48 bytes
  VERTEX|FRAGMENT
- heap (set 2, both): 0 SAMPLED_IMAGE[131072], 1 SAMPLER[2048], 2 STORAGE_IMAGE[131072], 3 UNIFORM_TEXEL_BUFFER[131072],
  4 STORAGE_TEXEL_BUFFER[131072]; stage COMPUTE|VERTEX|FRAGMENT; UPDATE_AFTER_BIND|PARTIALLY_BOUND on each binding;
  layout flag UPDATE_AFTER_BIND_POOL. Index 0 of each array is "no resource" (a valid null descriptor).

They are measured per GPU model and driver version (RTX 5050, 620.70.06 here). The S3 fix for constant bank 2 of
the dynamic uniform buffer (the cause of pb40b's Xid 13) is afa7fba, validated by pb40d.
