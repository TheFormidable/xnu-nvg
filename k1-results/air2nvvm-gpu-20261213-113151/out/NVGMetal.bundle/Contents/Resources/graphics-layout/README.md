# graphics-layout: the resolved words of NVGMetal's graphics pipeline layout

`rules.txt` (pb41, models 0 and 4; the same file as compute-layout/rules.txt), `vertex.txt` and `fragment.txt` are
research/nvvm_graphics/pb/payload/nvgmetal/rules.txt, layout-vertex.txt and layout-fragment.txt: the ICD's descriptor
layout entries of the fixed graphics layout (metal/core/nvg_device.h: set 0 vertex, set 1 fragment, set 2 heap, push
48 B VERTEX|FRAGMENT, fp 539be6755f7e8500) as each stage's compile got them. `build_macos.sh` puts the directory in the
bundle as `Resources/graphics-layout`; the device hands it to `nvg_shader_set_graphics_layout` (AIR->NVVM 72977cb).
Without the three files NVGMetal refuses render pipelines ("graphics layout NOT measured"); some but not all, or one
that does not parse, refuses the device. Any change to nvg_device's layouts needs a new pb41 round.

Not yet: the graphics S3 state words (nvg_s3_graphics_pipeline still uses the base block). pb42's fragment variants
fix that rule; until it is merged, render pipelines are for CPU checks only, not for the GPU.

Constexpr samplers: the reflection lists them under "resources" (kind "sampler", global "nvmtl.sampler.N", binding
160+N, "words" = AIR's constexpr descriptor). They do not come through Metal's API: NVGMetal creates the VkSampler from
those words and writes it at that binding of the stage's set.

`graphics-layout-tess/` and `compute-layout-tess/` (12-dic, pb50 and pb51 of the K1 11-dic 23:15): the same files for the layout
`NVG_TESSELLATION=1` makes (set 0 of the vertex band, the heap and the push range with TESS_CONTROL|TESS_EVAL: fp d406a6c7b5178aac
for models 0, 1, 2 and 4, f3a76a5eb989f60c for compute, whose heap set is the same one). `nvg_frontal_open` takes them instead when the
device has `caps.tess_layout`. rules.txt is the union of pb50 (models 0, 4, 5) and pb51 (0, 1, 2, 4), no conflicts; the compute
context 1 5 0 50 0 1 w29/w42 reads `const 288` there and `layout 14` in the fixed layout (the entry words differ), so the two
files are not interchangeable. `research/nvvm_graphics/tools/check_layout_data.py metal/frontal` checks every directory's dumps against its `#layout` lines.
