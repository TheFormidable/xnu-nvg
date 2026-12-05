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
