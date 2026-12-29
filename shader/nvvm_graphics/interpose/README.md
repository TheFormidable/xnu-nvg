# air2nvvm on the proprietary backend: the GLV interposer

> **Nota (24-dic-2026):** la refactorización movió ficheros. `air2nvvm.cpp` se troceó en `shader/nvvm_graphics/air2nvvm/src/`, las carpetas `s145`–`s148` se retiraron (lo vivo en `native/ngx/`, `native/inproc/cubin/`, `tools/cuinit/`) y las sondas Python de la raíz se borraron. Las rutas antiguas que siguen aquí son historia.

> `s145/` se retiró el 23-dic-2026 (está en el historial antes de `1296b7e3`); las órdenes `s145/...` de estas notas son registro, no se ejecutan.

Research path only. It puts the NVVM SOLID that air2nvvm makes from Metal AIR into the stage-145 in-process
driver, compiled by NVIDIA's own compiler inside the same VkDevice. The default path is unchanged: without
`NVG_LINK_INTERPOSE` the loader behaves exactly as before.

## How it plugs in

- `native/inproc/nvg_loader.c`: with `NVG_LINK_INTERPOSE=/abs/path/hook.dylib`, the loader calls the hook's
  `nvg_interpose_v1(module, name, real, &replacement)` for every vendor export before registering it.
  - It refuses as root, inside WindowServer and for a relative path.
  - The hook's path, SHA-256 and replacement count go into `nvg_inproc_identity` as `"interpose"`.
- `air2nvvm_hook.c` replaces only `libnvidia-glvkspirv`'s `__nvvm_p9Q27wN5qg`, the name lookup through which the
  ICD fetches the GLV* entry points. Every function it hands out is a plain forwarder. Two do more:
  - `GLVLowerToNVVMIR` records the shader's entry name, execution model and SPIR-V.
  - `GLVCompileNVVMIRToUCode` serializes the driver's own GLVC of the shader (`GLVSerializeGLVC`). Capture mode
    saves it. In substitute mode, a shader that is in the map is compiled instead from air2nvvm's GLVC
    (`GLVDeserializeGLVC` into a fresh request), and the NVuc goes into the driver's own result.
  - The YAML parts that belong to the device and driver are copied from the driver's GLVC of the same shader:
    `dp` (descriptor heaps, banks), `cgopts` (arch, register and shared-memory limits), `glvOptLevel` and
    `localSize`. Everything else is air2nvvm's.
- The vendor image is never written. A GLVC that does not deserialize or compile returns NVIDIA's error, so the
  pipeline fails visibly. Nothing falls back.

## Checked on the CPU (Linux, the unmodified 620.70.06 libraries, no GPU)

`test_hook_cpu.c` drives the ICD's own call order (`GLVCreateGLVCompilerInstance`, `GLVLowerToNVVMIR`,
`GLVCompileNVVMIRToUCode`) through the hooked lookup:

| test | result |
|---|---|
| capture of a GLSL compute | driver GLVC (18.7 KB), SPIR-V, req/creq words and NVuc saved |
| round trip: substitute the driver's own captured GLVC | ucode identical to the direct compile; only pointer words in the NVuc header differ |
| substitute air2nvvm's `core:integerOracle` (matched by name, `spv:` name and `fnv:` hash) | compile rc=0; ucode identical to air2nvvm's CPU compile (128 instructions) |
| map entry that does not match | the driver's own compile, untouched |

## On the RTX 5050

`s145/air2nvvm-run.sh TAG SECONDS [MetalTest args]` builds the hook. It then runs `s145/metaltest-run.sh` three
times, each with its own WindowServer and NVRM check:

1. **capture**: every shader compiles as today, and the hook saves the real contract per compile.
2. **compute**: the compute kernels of `core.metal` come from air2nvvm (`compute.map`).
3. **all**: the seven kernels of `all.map`.

`AIR2NVVM_VARIANTS` picks other maps by name (`interpose/<name>.map`), as in the round 8 plan below.

NVIDIA's disk shader cache points at a directory of each run, so a substituted NVuc is never served to an ordinary
run. `payload/` holds the GLVCs packed by `air2nvvm` and `tools/air2glvc.py` from the MetalTest AIR fixtures
(compiled by Apple's Metal toolchain); the reflection JSON sits next to each GLVC.

### Payload round 19 (visibleCaller: visible function tables)

visibleCaller calls one of two `[[visible]]` functions through a `visible_function_table`
(`air.get_function_pointer_visible_function_table(table, i)`, then an indirect call). NVIDIA's compiler gets one
function without function pointers, so air2nvvm does what MetalTest's SPIR-V translator does (n7 capture 099): the
table is a buffer argument of 64-bit entries holding a function id, 1 + the function's position among the visible
functions linked into the pipeline (`--visible f,g,..`; by default every `!air.visible` function in module order,
which is MetalTest's), and each indirect call becomes a switch over those ids with a direct call per function of the
call's signature, inlined afterwards. An id that names no linked function gives the zero value, as in the
translator's SPIR-V (calling such an entry is undefined in Metal). On the CPU ours is the driver's SASS instruction for
instruction (48, with the jump-table sections 16 and 0x1210 the driver's has), and so is the hook's own path (33
record words from the layout). n7g: 58 shaders ok, the other GLVCs byte-identical. `n19l.map` is `n18l.map` plus
visibleCaller (MetalTest's visible_function_table test).

Window n19:

    s145/air2nvvm-run.sh n19 900 --variants n19l --splice state,local,layout --tests-only

Window n19 (2026-12-04 04:51Z, 6684cd5): guard clean (WS 204, Xid 0), suite without FAIL, 80 substitutions, all
rc=0, no .ips. visible_function_table PASS (two visible functions called through a table, 1024 exact) with our
visibleCaller (#99, 33 layout words spliced).

### Payload round 18 (tessVert: tessellation evaluation)

tessVert is a post-tessellation vertex function (`[[patch(quad, 4)]]`), which MetalTest's SPIR-V gives the ICD as a
TessellationEvaluation entry (execution model 2: Quads, SpacingEqual, VertexOrderCcw). air2nvvm translates it as
NVIDIA's own lowering of that SPIR-V does (n7 capture 080):
- `[[position_in_patch]]` (float2) is `read.attribute.v2f32(0, 16, 0, 0, undef)`, the tessellation coordinate;
- `patch_control_point<T>` is read through an externally defined AIR function `(i32 i, ptr) -> { fields }`: air2nvvm
  gives it a body that reads each field at its location for vertex i, `read.attribute.<ty>(0, 19 + loc, 0, i, undef)`,
  and the inliner puts it in place;
- the attribute properties of a control-point slot add `4, 1, 5, 1` to the slot's own (`{19, 3, 2, 4, 1, 5, 1}` for
  location 0, read per vertex and written as the color output); outputs are a vertex function's.
air2glvc packs it with a tessellation evaluation template (`air2nvvm/templates/tese.*`: the vertex template with epi
shaderType 7, execModel TessellationEvaluation, mode 7 and the spacing and order declared). Spacing and vertex order
are pipeline state (Metal's partition mode and winding), not in the AIR: `air2glvc.py --tess <spacing>,<order>` sets
them, and build_payload takes them from the SPIR-V's execution modes, refusing any value not yet seen (only
SpacingEqual and VertexOrderCcw are mapped) and checking that the SPIR-V's control-point inputs are at the AIR fields'
locations. Triangle patches (`position_in_patch` float3: attribute 16 xy and z = 1 - x - y, epi mode 4) and
`[[patch_id]]` (attribute 2, 2) follow NVIDIA's own lowering of a GLSL evaluation shader on the CPU
(`air2nvvm/fixtures/oracle-tese`: same SASS as a hand-written AIR equivalent), which also named the other spacings
and the clockwise order; MetalTest has no triangle-patch test yet. On the CPU ours is the driver's SASS instruction
for instruction (64), with the same NVuc sections, and so is the hook's own path (`dp_template.py check`: model 2
template same as the driver). The interpolation is an fma where the driver's is fmul + fadd fast (both from air.mix).

Also in this round: lowerWordAccess now rewrites loads and stores in program order instead of the order of a
pointer-keyed map, so air2nvvm's output no longer varies between runs (only the order of declarations changed:
hazardRead, halfOracle, incr and mathOracle; payload/ keeps the previous GLVCs, same bitcode otherwise).
n7g: 57 shaders ok. `n18l.map` is `n17l.map` plus tessVert (model 2), so tessellation_quad runs all three of its
functions from air2nvvm.

Window n18:

    s145/air2nvvm-run.sh n18 900 --variants n18l --splice state,local,layout --tests-only

Window n18 (2026-12-04 04:43Z, 042afba): guard clean (WS 204, Xid 0), suite without FAIL, 79 substitutions, all
rc=0, no .ips. tessellation_quad PASS with all three of its functions from air2nvvm: tessFactors (#78, #83),
tessFrag (#79) and tessVert, the first tessellation evaluation stage (#80, model 2).

Window n17 (2026-12-04 04:37Z, 684088a): guard clean (WS 204, Xid 0), suite without FAIL, 78 substitutions, all
rc=0, no .ips. tessellation_quad PASS with our tessFactors (#78, #83) and tessFrag (#79).

### Payload round 17 (tessFactors: 16-bit storage)

tessFactors (tess.metal) writes the half tessellation factors of a quad patch: six `store half` to a storage buffer,
2-byte aligned, which air2nvvm refused ("needs 8/16-bit storage"). NVIDIA's own lowering of the same shader (n7
capture 078) stores them with an access chain to a half element and `nv.glv.store_p1_h_h_i(p, v, 2, INT_MAX, 2, 0,
undef)`. air2nvvm now emits that form for an aligned halfword store to a storage buffer. The compiler places a
chain's element by the stride the binding records give, not by the chain's type operand or the global's type (with
uint records both put halfword n at byte 4n), so a buffer that takes a halfword store is declared `{ half v[]; }`:
records with stride 2, size 2, type f16 (the element words of the driver's own records for 078), the global
retyped `{ [0 x half] }` and its 32-bit chains indexing 2 * word. Halfword stores to threadgroup memory and byte
stores are still refused. On the CPU ours is the driver's SASS instruction for instruction (48, six STG.E.U16), and
so is the hook's own path (dp/cgopts from the template, 19 record words from the layout). n7g: 56 shaders ok, the
other 55 GLVCs byte-identical. `n17l.map` is `n16l.map` plus tessFactors (used by tessellation_quad, whose
post-tessellation vertex shader the driver still compiles).

Window n17:

    s145/air2nvvm-run.sh n17 900 --variants n17l --splice state,local,layout --tests-only

### Payload round 16 (texBufferRead)

texBufferRead reads a `texture_buffer<float, access::read>`, which MetalTest's SPIR-V declares as a uniform texel
buffer (OpTypeImage Buffer, Sampled=1) at set 0 binding 32. `spv_layout.check` expected a combined image for a
texture and refused it; the driver's record for that binding is the texture record ours already writes (type 0xb3,
`texture_type('buffer')`), so the check now accepts a sampled Buffer image for a texture. On the CPU ours fetches
from the same descriptor (`c[2][0x280]`, TLD 1D) and adds 0.5; it stores the four words with a bounds check each
where the driver's stores one 128-bit word. The hook's own path gives the same SASS (27 record words from the layout).
n7g: 55 shaders ok, every other GLVC byte-identical. `n16l.map` is `n15l.map` plus texBufferRead.

Window n16:

    s145/air2nvvm-run.sh n16 900 --variants n16l --splice state,local,layout --tests-only

Window n16 (2026-12-04 04:13Z, 219a18d; it includes round 15): guard clean, suite without FAIL, 76 substitutions, all
rc=0. simd_permute_vote_quad passes with our simdOps (#37), simd_reduction_shuffle with our simdOracle, and the
texture-buffer test with our texBufferRead (#62, #64).

### Payload round 15 (simdOps)

simdOps (simd2.metal: exclusive and inclusive prefix sums, shuffle xor/up/down, broadcast, max/min/and/or/xor
reductions, ballot, all/any, quad_sum, quad_shuffle) compiled on the CPU since round 12 but was refused by
build_payload's section check: the driver's NVuc has sections 23, 55, 58 and 83 that ours lacks. They describe
subroutines: in the driver's simdOps, 58 lists two code ranges (offset, size) that its CALL.REL targets, 55 has one
record per function (aux 3: the entry and the two), and 83 and 23 come with them. Ours is a single function with no
CALL (224 instructions against the driver's 392; its reductions use REDUX when every lane is active and a loop over
the active lanes otherwise), so `build_payload.py` now lets those four be missing when ours has no section 58. Nothing
else changed (n7g: 54 shaders ok, every other GLVC byte-identical). The hook's own path gives the same SASS
(`payload/own/simdOps.glvc`, 19 record words from the layout). `n15l.map` is `n14l.map` plus simdOps.

Window n15:

    s145/air2nvvm-run.sh n15 900 --variants n15l --splice state,local,layout --tests-only

### Payload round 14 (argument buffers: textures and samplers they hold)

argumentOracle reads a texture and a sampler from an argument buffer (`constant Args&`, MetalTest's argument.metal).
MetalTest's translator stores each handle as a 64-bit value whose low word is a heap index: the texture's low 17 bits
(0 selects 1) in the image heap at set 2 binding 0, the sampler's low 11 bits in a sampler heap at set 2 binding 1.

- air2nvvm: a texture or sampler argument of a sample/gather that is a load from memory is such a handle. The image
  type comes from the AIR function name (`air.sample_texture_2d.v4f32`); the index is a 32-bit load from the
  handle's own address, and the descriptor is the heap element through the typed chain of round 13. The sampler heap
  is a new global, `nvmtl.smpheap` (reflection kind `smpheap`). A handle used other than to sample is refused.
- `glvc_records.smp_heap`: the driver's records for `sampler[]`, the image heap's array record and a sampler element
  with word 37 = 0x100 (no 30/32). `spv_layout.py` accepts set 2 binding 1 `sampler[]`.
- On the CPU (n7g rebuilt, 53 shaders, 52 before): argumentOracle's SASS reads the texture handle at +0x10 and the
  sampler at +0x18 of the argument buffer, the texture descriptor at heap base + 4*(idx + 0x800) and the sampler from
  `c[3][idx*4]`, ORs them and samples, all as the driver's NVuc does. The difference is the translator's null check of
  `input` (the driver's skips the load when the pointer is 0; Metal does not). The other 52 GLVCs are unchanged
  (sampleCompare and samplerModes only reorder two declarations; same SASS).
- The hook's own path gives the same SASS: `payload/own/argumentOracle.glvc` (dp_template), its 37 record words from
  `resolve_layout.py` with the no-lower rules (identical to the splice), and the local size.
- `n14l.map` is `n13l.map` plus argumentOracle.

Window n14:

    s145/air2nvvm-run.sh n14 900 --variants n14l --splice state,local,layout --tests-only

Window n14 (2026-12-04 04:08Z, 9e46c69): guard clean, Xid 0. Suite: 45 without FAIL (UNVERIFIED only because of the
interposer) and 4 unsupported, the same as n13; 71 substitutions, all rc=0, argumentOracle among them (#11, 37 layout
words), so argument_buffer_texture_sampler now runs our shader and passes.

### Payload round 13 (the heap index fixed)

The heap index was dropped because the chain had no type operand. Every accesschain air2nvvm emits in mode 3 takes the
pointee type as its second operand (`chain(g, %T undef, i...)`), and the heap chain was written without it, as the
driver's mode-1 NVVM writes it. In mode 3, gpucomp then took the array stride as 0, so even a constant index 7 was
dropped. With `nv.glv.accesschain._p4_i._p4_a0_i.3_i(heap, [0 x i32] undef, 0, idx)`, a constant 7 gives
`heap + 0x2000 + 28`, and the table index gives the driver's own sequence, instruction for instruction:
`LDCU c[2][0x200]; & 0x1ffff; max(idx, 1); + 0x800; LEA heap_base(c[0][0x270])`.

- The heap element's words 30, 32 and 37 are resolved words that neither splice copies (0x2000, 1 in compute and
  0 in fragment, 0x100 in all 28 of n7g's heap compiles). `glvc_records.tex_heap` writes them. Without 0x2000, ours
  read the heap 0x800 entries too low.
- n7g rebuilt: 52 shaders compile with the driver's NVuc sections. composite is no longer refused, because its
  local memory came from the same bug. The 11 heap GLVCs and composite changed, and every other GLVC is
  byte-identical. On all twelve, the SASS reads the heap index as the driver's does: the same `c[2]` table entry,
  mask and `+0x800`.
  - The remaining differences are the driver's `enableTxqToLdgOptimization`, where image sizes come from header
    loads instead of TXQ.
  - The same holds through the hook's own path: payload/own, the record words from `resolve_layout.py`, and the
    local size.
- `resolve_layout.py --check`: 51 of 51 identical to the splice. `dp_template.py check`: 85 of 85 compiles have the
  driver's dp/cgopts.
- `n13l.map` is `n11l.map` plus the twelve, from `payload/own`. `n13.map` is the same on `n11.map`, with
  textureWrite and texBufferWrite back now that w28 is closed.

Window n13 (only after the SASS check above, as with every map):

    NVG_AIR2NVVM_SPLICE=state,local,layout AIR2NVVM_VARIANTS="capture n13l" s145/air2nvvm-run.sh n13 900 --tests-only
    s145/air2nvvm-run.sh n13s 900 --variants capture --scene-only --frames 600 --snapshot-frames 0,240,599
    s145/air2nvvm-run.sh n13s 900 --variants n13l --splice state,local,layout --scene-only \
        --frames 600 --snapshot-frames 0,240,599 --reference $PWD/s145/runs/n13s-capture/report.json

Window n13 (2026-12-04 03:50Z, 00844c8): guard clean.

| run | result |
|---|---|
| n13-n13l (suite) | 45 without FAIL (UNVERIFIED only because of the interposer, 4 unsupported); 72 substitutions, all rc=0. Every heap shader ran ours: storage_texture_write_read, argument_buffer_texture_sampler, texture_array_mipmaps, texture_formats_sampling, sampler_address_lod_compare and cube_and_volume_textures pass, where n12 had 5 FAIL |
| n13s-n13l (scene) | 334.6 FPS against the driver's 138.8; PSNR 80.69 / 74.03 / 77.42 dB, the same as n11, now with bloom (3) and composite ours; 9 substitutions, rc=0 |

Before the window, the expectation was: the 45 of n11 plus textureRead, sampleTexel, readTexelInt/Uint, samplerModes, sampleLevel, sampleCompare,
cubeSample, volumeRead and arrayMipOracle without failures. The scene should keep n11's PSNR, now with bloom and
composite ours.

### Payload round 12 (sampled textures from the bindless heap)

MetalTest's translator puts every sampled texture (a `[[texture(n)]]` without write access) in the bindless heap:
`image[]` at set 2 binding 0, indexed by the low 17 bits of address-table entry 64+n (0 selects 1), with the sampler
handle ORed in as before (n7g: textureRead, sampleTexel; the driver's NVVM does exactly this). Eleven shaders were
left with the driver for that reason.

- `air2nvvm --tex-heap`: that ABI. One heap variable per image type (`nvmtl.heap.<dim><comp>`, `[0 x i32]`), read
  once at the top of the entry through `nv.glv.accesschain._p4_i._p4_a0_i.2_i` as the driver writes it; the address
  table then has 64+n+1 entries (its record says so). `--static-sampler-base b`: the binding of a constexpr sampler
  (MetalTest: 160 in a shader without sampler arguments; NVMTL: 176).
- `glvc_records.tex_heap`: the array record (class 0x41) and the handle element, as the driver's. `glvc_splice`
  now also copies word 31 of a bound array (the heap array's element stride, 4).
- `build_payload.py`/`spv_layout.py`: a layout with set 2 binding 0 `image[]` gets `--tex-heap`; the heap's image type
  (dimension, component) must match ours. The constexpr sampler's binding is read from the layout only when exactly one
  sampler binding is unexplained.
- n7g rebuilt: 51 shaders compile on the CPU with the driver's NVuc sections (40 before, none lost; the 40 GLVCs are
  byte-identical). New: textureRead, arrayMipOracle, sampleTexel, readTexelInt, readTexelUint, samplerModes,
  sampleLevel, sampleCompare, cubeSample, volumeRead, bloom. `resolve_layout.py --check`: 51 of 51 identical to the
  driver's words; C and Python identical on 45 cases; `dp_template.py check`: 24 of 24 compiles with the driver's
  dp/cgopts.
- Still with the driver: argumentOracle (a sampler heap at set 2 binding 1, argument buffers), composite (ours uses
  local memory the driver's does not: NVuc section 21, refused), the MetalFX shaders (no AIR fixture).
- `n12.map`: `n11.map` plus the eleven, from `payload/own`.

**Not usable as built in round 12 (found after d81bdce; fixed in round 13 above).** The CPU compile has the driver's NVuc sections, but its SASS does not have
the driver's semantics: the heap index is ignored. Ours loads the descriptor at `c[0][0x270] + 0` (the heap base, slot
0) and never reads table entry 64; the driver reads `c[2][0x200]`, masks it, takes max(idx, 1), adds 0x800 and loads
`heap + 4*(idx + 0x800)` (`sass.py dis` of both). Window n12 (launched before this was found) agrees: 5 FAIL, guard
clean, Xid 0. What was ruled out on the CPU: the tex flag 0x2000 the driver sets (`8227` against our `35`), the load
name `nv.glv.load_i_p4_i_i`, the order of the chain indices, a struct-wrapped heap global, a sized heap array, the
array record's length, and the heap element's words 30/32/37 (0x2000, 1, 0x100 in the driver's record, 0 in ours;
with them our offset becomes 0x2000 but the index is still dropped). With every heap record word equal to the
driver's, the index is still dropped, so the difference is in how GLVCompileNVVMIRToUCode treats the heap access in
mode 3 (ours) against mode 1 (the driver's), which the CPU harness cannot run (mode 1 GLVCs crash it). `n12.map` is
removed; the heap GLVCs stay in `payload/` but no map names them.

### Payload round 11 (air2nvvm's own dp and cgopts)

After round 10, the driver's GLVC still supplied the whole dp and cgopts sections and glvOptLevel. Each key of
those sections is now classed, in `tools/dp_template.py`, as one of three kinds:

- device: the same in every compile of an execution model in captures n7g, n8 and n8s (VPC offsets, banks,
  feature flags of this driver and GPU). They form a per-model template in `interpose/dp-templates/model-<m>.yaml`.
  `derive` checks that no undeclared key varies: 0 do.
- state: what the ICD knows from the pipeline, not from the shader. These are the render-target blend and formats,
  the fragment output mask, the outputs the next stage reads, the vertex mode, and the workgroup size, which Metal
  sets at dispatch.
- shader: air2nvvm's own values. The shader and app hashes become our identity (SHA-256 of our bitcode). The SOLID
  version and canReplaceConstantDepth stay ours. The shared memory comes from our threadgroup arrays. The register
  targets per CTA count follow from the workgroup size, with a formula checked against all 83 compute compiles
  captured: 4 partitions of 16K registers, at most 48 warps and 24 CTAs per SM, rounded down to 8 and capped at
  255.

`dp_template.py check`: on all 68 captured compiles of the 39 mapped shaders, our dp/cgopts plus the pipeline's state
keys equal the driver's, apart from the hashes and the two keys we keep. Compiled on the CPU with NVIDIA's libraries
(`harness/probe_stages`, mode 3), the NVuc code of all 39 is identical to that of the n10 splice. Only the NVuc
header bytes that carry the hashes differ.

- `interpose/payload/own/`: every mapped GLVC with its own dp/cgopts and glvOptLevel 2 (`dp_template.py payload`).
- The hook's `NVG_AIR2NVVM_SPLICE` gains `state`: only the pipeline-state keys of the driver's dp/cgopts, with the
  register targets recomputed from the pipeline's workgroup size. `test_splice_cpu.c` runs the hook's own splice
  on files: on the 68 compiles, `state,local,records` gives byte-identical GLVCs to the Python twin.
- `n11.map` is `n9.map` with `payload/own`. `n11l.map` is the same without textureWrite and texBufferWrite.

With `NVG_AIR2NVVM_SPLICE=state,local,layout`, what still comes from the driver is only pipeline state (blend,
formats, output masks, vertex mode, workgroup size). NVGMetal knows all of it from the Metal pipeline descriptor.

Window n11:

    # 1. suite: dp/cgopts and record words ours, only pipeline state from the driver
    NVG_AIR2NVVM_SPLICE=state,local,layout AIR2NVVM_VARIANTS="capture n11l" s145/air2nvvm-run.sh n11 900 --tests-only
    # 2. scene, against a driver reference of this window
    s145/air2nvvm-run.sh n11s 900 --variants capture --scene-only --frames 600 --snapshot-frames 0,240,599
    s145/air2nvvm-run.sh n11s 900 --variants n11l --splice state,local,layout --scene-only \
        --frames 600 --snapshot-frames 0,240,599 --reference $PWD/s145/runs/n11s-capture/report.json

Expected: 45 of 45 and the scene with n10's PSNR, since the code is the same. Each substitution should log
`state(N keys) layout(N words)`.

Window n11 (3996262): guard clean (Xid 0, no counter rose).

| run | result |
|---|---|
| n11-n11l (suite) | 45 of 45 without failures (4 unsupported); 54 substitutions, all `state(...) layout(...)` with compile rc=0, none refused |
| n11s-n11l (scene) | 340.14 FPS (p50 2.892 ms) against the driver's 139.12 FPS (n11s-capture); PSNR 80.69 / 74.03 / 77.42 dB, the same as n10 |

Every shader air2nvvm translates now runs on the RTX 5050 with its own bitcode, record words, dp, cgopts and
glvOptLevel. Only the Metal pipeline's own state (blend, formats, output masks, vertex mode, workgroup size) is
read from the driver's GLVC.

### Payload round 10 (record words from the pipeline layout, without the driver's GLVC)

The step towards a GLVC contract without SPIR-V: the resolved words of each type record (descriptor kind,
constant-bank or heap slot, push offsets, threadgroup element size) are now computed from the descriptor layout
that Lower is given (`in+0x48`), instead of being copied from the driver's own GLVC of the same shader.

- `tools/derive_resolved.py --no-lower` derives the rules for a GLVC that never went through Lower. The context of
  a record now includes the binding's descriptor kind (word 1 of its layout entry: 1 inline in the constant bank,
  0x31/0x32 behind the per-set table, 0x30 and 4 in the set-2 heap). Push member offsets are `w29 = w13 + 0x20` in
  compute (w13 is the member's byte offset; `+0` in model 1). From the n9 dump plus capture n7g: 998 of 1001 pairs
  explained (`results/620.70.06-sm120/resolved-rules-n9-nolower.{txt,json}`). Two of the three open pairs are
  composite member counts, which stay air2nvvm's anyway. The third is w28 of a texture inline in the constant bank
  (2 at bindings 0x20 and 0x1e0, 3 at 0x1e1). It could be `2 + (binding & 1)` or `2 + (slot >> 2 & 1)`, and
  MetalTest's layout cannot tell them apart, so it stays open and nothing is guessed. The Lower-relative rules
  (`resolved-rules-n9.txt`) now explain 1008 of 1008, but their w28 rule (`binding - 0x1de`) is fitted to these two
  bindings and is not used.
- `tools/resolve_layout.py` applies them to air2nvvm's GLVC. `--check` compares with what the splice copies from
  the driver. 37 of 39 payload shaders are identical, including the five scene shaders (`results/.../resolve-layout-check-n9.txt`).
  textureWrite and texBufferWrite are refused (open w28).
- `interpose/layout_resolve.h` is the same in C, shared by the hook and `test_layout_resolve.c`. On all 34 cases
  with a dumped layout, Python and C write identical GLVCs and refuse the same two shaders. Rules for C are in
  `interpose/rules-n9.txt` (`derive_resolved.py --no-lower --c-rules`).
- The hook keeps a copy of the layout of each lowered shader that is in the map. `NVG_AIR2NVVM_SPLICE` gains
  `layout`: the record words come from that layout and `NVG_AIR2NVVM_RULES`, and a record without a rule refuses
  the compile. With `records` as well, the driver's words are used and the layout's are only compared with them
  (log `layout-check(N words differ from the driver's)`). `s145/air2nvvm-run.sh` passes both variables through, and
  the rules default to `rules-n9.txt`.
- `n10l.map`: `n9.map` without textureWrite and texBufferWrite.

Update (2026-12-04, CONTRACT §11j): the descriptor kind and bank slot of a layout entry are per stage (words
1+model and 15+model), and the rules now carry the fingerprints of the layouts they were derived from (`#layout`
lines, `layout_fp` / `lr_fp`); any other layout of that model is refused. With the per-stage context w28 closes as
`bit 14 2 2` (2 + bit 2 of the slot): 999 of 1001, `--check` 39 of 39, C and Python identical on the 34 cases.
`n9.map` can be used again in `layout` mode.

Still from the driver's GLVC in this round: dp, cgopts, glvOptLevel and localSize. Limit: a single MetalTest
pipeline layout per pipeline kind (one graphics, one compute). Constant rules may depend on that layout until a
capture with other layouts confirms them.

Window n10:

    # 1. the whole suite and the scene as n9 (driver words), the layout's only compared: layout-check in the log
    s145/air2nvvm-run.sh n10c 900 --variants "n9" --splice dp,cgopts,opt,local,records,layout --tests-only
    # 2. every record word from the layout (no driver records), suite and scene
    NVG_AIR2NVVM_SPLICE=dp,cgopts,opt,local,layout AIR2NVVM_VARIANTS="capture n10l" s145/air2nvvm-run.sh n10l 900 --tests-only
    s145/air2nvvm-run.sh n10s 900 --variants capture --scene-only --frames 600 --snapshot-frames 0,240,599
    s145/air2nvvm-run.sh n10s 900 --variants scene --splice dp,cgopts,opt,local,layout --scene-only \
        --frames 600 --snapshot-frames 0,240,599 --reference $PWD/s145/runs/n10s-capture/report.json

Expected: 45/45 in both suites (the two texture tests keep the driver's shader in run 2). Run 1 should log
`layout-check(0 words differ` for every substitution except textureWrite/texBufferWrite, which log the open rule
and still compile with the driver's words. The scene's PSNR should be the same as in n9. `--reference` takes an
absolute path (it is resolved from the run's own directory; the first n10 scene run failed on the relative one).

Window n10 (8120490): guard clean (WindowServer 204 unchanged, Xid count 16 before and after, no NVRM counter rose).

| run | splice | result |
|---|---|---|
| n10c-n9 | records + layout check | 45 of 45 without failures (4 unsupported); 54 substitutions with `layout-check(0 words differ)`, the 4 textureWrite/texBufferWrite ones log the open w28 and compile with the driver's words |
| n10l-n10l | layout only | 45 of 45 without failures; all 54 substitutions with `layout(N words)`, compile rc=0 |
| n10s2-scene | layout only | 339.71 FPS (p50 2.909 ms, GPU p50 2.561 ms) against the driver's 139.18 FPS (n10s-capture); PSNR against the driver 80.69 / 74.03 / 77.42 dB, the same as n9 |

The suite and the scene now run on the RTX 5050 with no record word taken from the driver's GLVC. Still from it:
dp, cgopts, glvOptLevel and localSize.

### Payload round 9 (after window n8: the two failures, the scene's other shaders)

Window n8 (0abe958 + 37ebff8): no Xid, WindowServer intact. 43 of 45 tests passed with air2nvvm's shaders; the scene
ran at 316 FPS against the driver's 140 (fractal pass 2.468 ms against 6.182 ms; 2.782 ms with MetalTest's fixed
SPIR-V translator), PSNR 69.2 to 69.8 dB against the driver's image. Fixed since:

- half_conversion_math (`got -299.852753 expected -299.75`): NVIDIA's optimizer folds `fpext(fptrunc float to
  half)` back to the float. The driver's bitcode converts with `llvm.nvvm.cvt.f16.f32(i32 4, x)`; air2nvvm now does
  too, and halfOracle's SASS is the driver's instruction for instruction (F2FP.F16.F32.PACK_AB, HMUL2, HADD2.F32).
  floatOracle (`half(x*0.5)`), sceneFragment and geometryFrag (half4 results) had the same lost rounding.
- discard_depth_export (`fragment depth 0.25 rejects z 0.5`): the driver's dp has `canReplaceConstantDepth: true`,
  under which the compiler drops a constant fragment depth from the NVuc (the driver's NVuc has no depth write
  either; the ICD gets the value some other way that the substituted compile does not provide). The splice (hook
  and glvc_splice.py) now keeps air2nvvm's `false`: the NVuc writes 0.25 to R5 and its SPH sets the depth bit.
- geometry / geometryFrag: vertex shaders now use `llvm.nvvm.{sin,cos}.approx.f32` (llvm.sin/cos made the compiler
  return success with no NVuc in a vertex shader; in compute and fragment code they become the same MUFU.SIN/COS),
  `usesInstanceIndex` is set when instance_id is read, and instance_id adds driver constant bank 0 offset 4 to the
  hardware instance as NVIDIA's own Lower does (n8 `082/022-0-main.lower.glvc`); our SASS now has the driver's
  `LDCU c[0x0][0x4]` + IADD. Varyings by declaration order, confirmed by the driver's SASS (spv_layout.ORDER_CONFIRMED).
- The lowering dump buffer was 64 KiB and cut set 0 at binding 186; it is 4 MiB now (binding 640 is the table).

From the n8 dump: GLVLowerToNVVMIR does not write the resolved record words. In 89 of 99 compiles the GLVC right
after Lower lacks words the ICD's compile request has (SSBO w29/w42 = layout entry word 20, the constant-bank slot of
the buffer address; push members w29 = 0x20 + 4i), so the ICD fills them in between Lower and the compile.

sceneFragment (nvdisasm, CPU = Mac for ours):

| | instructions | registers | local | BRX | FFMA | FMUL | FADD | MUFU |
|---|---|---|---|---|---|---|---|---|
| air2nvvm | 1975 | 37 | 0 | 0 | 86 | 659 | 275 | 181 |
| driver, old SPIR-V | 2578 | 40 | 16 B (4 LDL, 4 STL) | 9 | 289 | 464 | 106 | 184 |
| driver, new SPIR-V (w13t) | 2143 | 38 | 0 | 0 | 283 | 466 | 106 | 184 |

37, 38 and 40 registers all round to 40 per thread: 51 warps' worth of the SM's 64K registers, above the 48-warp
limit, so occupancy is the same for the three. The fixture AIR is `-fno-fast-math`, hence few FFMA.

| map | adds |
|---|---|
| `scene.map` | sceneFragment under both SPIR-V forms (aea1f8ba7bb3c598 and w13t's 6c4ceb86d7ca8a43, same GLVC), fullscreen, geometry, geometryFrag, animate |
| `n9.map` | `n8.map` plus the scene shaders above |

Window n9:

    # 1. the suite with the full lowering dump, then the two fixes and everything
    NVG_AIR2NVVM_LOWERDUMP=1 AIR2NVVM_VARIANTS="capture vf compute2 n9" s145/air2nvvm-run.sh n9 900 --tests-only
    # 2. the scene with the driver's shaders (reference, baseline)
    s145/air2nvvm-run.sh n9s 900 --variants capture --scene-only --frames 600 --snapshot-frames 0,240,599
    # 3. the scene with every shader air2nvvm translates, against run 2
    s145/air2nvvm-run.sh n9s 900 --variants scene --scene-only --frames 600 --snapshot-frames 0,240,599 \
        --reference $PWD/s145/runs/n9s-capture/report.json

### Payload round 8b (the opt-2 compiler crashes; not needed for window n8, which keeps 0abe958)

The ten corpus functions that crashed NVIDIA's compiler at `glvOptLevel` 2 (all SIGSEGV inside gpucomp) had two
causes, each reduced with `llvm-reduce` on the GLVC path (round trip through LLVM 18 bitcode crashes the same way):

- agg_ops, nvconv{3,4,5}_{s,t,k} (gpucomp+0x1765059): a scalar load or store straight on an aggregate alloca.
  Opaque pointers fold the zero GEP (`getelementptr [4 x float], ptr %a, 0, 0`) that typed-pointer IR always had;
  minimal case `%a = alloca [4 x float]` + `store float 0.0, ptr %a`, and the same store through a GEP compiles.
  air2nvvm now routes those accesses through an explicit inbounds GEP to the first scalar member (same address).
- geometry (gpucomp+0x376ebf3): `llvm.vector.reduce.or.v3i1` (Metal `any()` of a float3 test). Written as scalar ors
  it compiles. air2nvvm now expands every integer `llvm.vector.reduce.*` into extractelement + the scalar operation.

Corpus at opt 2 (`results/620.70.06-sm120/air-corpus-opt2/`): 0 compiler errors, 332 compile (the corpus has no
driver GLVC to take resolved record words from, so its opt-2 code is not representative; only the crash is).
Payload: only the four shaders with a reduction change. dispatchShape now has the driver's 91 instructions and the
same memory operations; indirectTarget the same count with the test inverted; textureWrite 32 against 40 before;
sceneFragment 1976 (padded count; 1959 in nvdisasm) against 2000. Every other NVuc keeps the same code.

### Payload round 8 (for window n8: vertex/fragment, more compute, the scene, the lowering dump)

Built by `tools/build_payload.py` from capture n7g. `payload/manifest.json` lists every captured shader with its
status and the reason when it was left out. The CPU compile of every GLVC below has the driver's NVuc sections; the
vertex and fragment NVucs read and write exactly the attributes of the driver's (`a[...]` in nvdisasm).

| map | what air2nvvm replaces | MetalTest decides |
|---|---|---|
| `vf.map` | testVert, testFrag, fullTri, solidFrag, discardDepthFrag, primFrag, stageInVert, stageInFrag, meshFrag, tessFrag, dualFrag, mrt8Frag | raster_*, discard_depth_export, points_lines_strips, vertex_descriptor_instancing, mesh_shader, tessellation_quad, mrt8_formats, dual_source_blend, programmable_sample_positions |
| `compute2.map` | makeIndirect, mathOracle, halfOracle, int32Oracle, int64Oracle, dispatchShape, bigGrid, makeDispatchArgs, indirectTarget, hazardWrite, hazardRead, texBufferWrite, packedReads (both ABIs), incr | the oracles of each |
| `scene.map` | sceneFragment and its vertex shader fullscreen | the scene against a driver reference (PSNR) |
| `n8.map` | all of the above plus the seven of `all.map` | the whole suite |

dualFrag: air2nvvm wrote both dual-source outputs to render target 0; `[[color(0), index(1)]]` now goes to render
target 1 as in the driver's NVuc, which ours now equals instruction for instruction and section for section.
mrt8Frag: ours also writes w of render target 6, which the driver's leaves out (it knows the attachment format;
the hardware drops components a format does not have, and Metal's function returns all four).

Left with the driver, and why: primVert (its vertex-output map differs from the driver's), geometry/geometryFrag (two float3 varyings: the SPIR-V has no names to place them), everything in the bindless set 2
(textures, argument buffers), visible function tables.

sceneFragment on the CPU: 1989 instructions against the driver's 2578, no jump table (the driver's has 9 BRX), no
local memory (the driver's has 16 bytes, 4 LDL and 4 STL), 37 registers allocated against 40 (highest R34 against
R37), 86 FFMA, 659 FMUL and 275 FADD against 289, 464 and 106 (`-fno-fast-math` AIR keeps multiply and add apart
unless the source asks for fma; the SPIR-V lets the driver contract them), 181 MUFU against 184. Fewer registers
can mean more warps per SM, but only the GPU run says what the frame time does.

Window n8, in this order (every run keeps the WindowServer/NVRM guard of metaltest-run.sh (no longer in the repo)):

    # 1. the suite: capture (with the lowering dump) and three substituted runs
    NVG_AIR2NVVM_LOWERDUMP=1 AIR2NVVM_VARIANTS="capture vf compute2 n8" s145/air2nvvm-run.sh n8 900 --tests-only
    # 2. the scene with the driver's shaders: the image reference and the performance baseline
    s145/air2nvvm-run.sh n8s 900 --variants capture --scene-only --frames 600 --snapshot-frames 0,240,599
    # 3. the scene with sceneFragment and fullscreen from air2nvvm, compared with run 2
    s145/air2nvvm-run.sh n8s 900 --variants scene --scene-only --frames 600 --snapshot-frames 0,240,599 \
        --reference $PWD/s145/runs/n8s-capture/report.json
    # 4. the ICD's capabilities for group E (read-only: no device, no submission)
    bash native/inproc/build_icd_caps.sh && build/icd_caps build/libnvg_vulkan.dylib > s145/runs/n8-icd-caps.json

`NVG_AIR2NVVM_LOWERDUMP=1` adds, per compile, `N-*.lower.txt` (what GLVLowerToNVVMIR was given: the 0x88 bytes it
reads, the descriptor-layout entries) and `N-*.lower.glvc` (the GLVC right after Lower). Comparing `.lower.glvc`
with `.icd.glvc` tells whether Lower or the ICD afterwards writes the resolved record words: on the CPU, Lower reads
nothing of the layout entries but one flag byte (+0x81), and its GLVC has none of them.

### Payload round 5 (after n6: SASS checked with nvdisasm)

n6 (6e33b3d) passed 12/12 with all seven kernels from air2nvvm, and no new Xid. NVIDIA's disassembler (nvdisasm,
cloud only) then compared each NVuc with the driver's one for the same SPIR-V (`tools/sass.py`,
`results/sass-n5/` on the research branch). Two kernels change:

- **atomicOracle**: device atomics now carry `syncscope("device")`, which compiles to `REDG.E.ADD.STRONG.GPU`
  like the driver. Before, they were `.STRONG.SYS`: still correct, but system scope.
- **simdOracle**: over a full warp, `simd_sum` is now one `REDUX.SUM`, NVIDIA's own lowering. Before, it was a
  loop with one shuffle per lane. The loop remains for partial warps.

The other five GLVCs compile to byte-identical code. All sections still match the driver's NVuc. A first try of the
REDUX path built a jump table in constant bank 1 (sections 16 and 0x1210), and build_payload refused it.

### Payload round 4 (after the n5 window: groupOracle)

n5 (80213ab) had no new Xid. With `compute.map` (integerOracle, atomicOracle, specialize from air2nvvm) MetalTest
passed 12/12: the first AIR-to-NVVM kernels correct on the RTX 5050. With `all.map` (seven kernels) it passed 11/12:
`threadgroup_memory_barriers` (groupOracle) read 0 where 2016 was expected. Its native loads and stores of the
threadgroup array compiled to STS/LDS from shared offset 0x100, outside the block the ICD sizes. The fix
(CONTRACT.md §11f), checked against the n5 capture:

- air2nvvm retypes every threadgroup global to `[N x i32]` and reaches it only through
  `nv.glv.accesschain._p3_i._p3._a<N>_i.2_i` + `nv.glv.load_i_p3_i` / `store_p3_i_i` (the word lowering the storage
  buffers already use; 8/16-bit stores and threadgroup atomics are refused for now);
- the hook (and `tools/glvc_splice.py`, byte-identical on all seven kernels) also copies the two words the ICD resolves
  in a threadgroup array record (array word 31, element word 26) from the driver's n-th threadgroup array, and refuses
  the compile when the driver's array differs in size or the words are not resolved.

groupOracle now compiles on the CPU to the same shared-memory sequence as the driver's NVuc (`STS [R2.X4]`,
`LDS [R2.X4]`, `LDS [R3.X4]`, `STS [R2.X4]`, `LDS [0]`; 40 instructions vs 48, same sections). The other six GLVCs
compile to byte-identical code. `group.map` substitutes groupOracle alone; `all.map` all seven. simdOracle and
textureWrite were substituted twice in n5 because MetalTest builds two pipelines from the same SPIR-V (same FNV-1a).

### Payload round 3 (after the n4 window: Xid 13)

n4 compiled the substitution (mode 3, no fault) but integerOracle's kernel faulted the GPU (Xid 13). Its NVuc carried
section 59, relocations of `nvmtl.buf.0/1`: native loads and stores through a storage-buffer pointer make NVIDIA's
compiler treat the block as a relocated global, which the ICD never patches. The Mac's NVuc is identical to the
CPU's, so this is now caught on the CPU. What fixes it, all checked against the n4 capture:

- **Resolved record words.** The ICD's lowering writes, into each type record, where the pipeline layout put the
  resource (words 3, 26-29, 38-44: descriptor kind, constant bank / heap location; per push member its location).
  Without them the compiler cannot place a storage buffer or a push member: no LDG/STG at all (NVIDIA's own GLSL
  included), or everything behind an access chain is deleted at glvOptLevel 2. The hook now copies them from the
  driver's GLVC of the same shader (`records`, on by default; a resource the driver's GLVC does not have refuses
  the compile), byte-identical to `tools/glvc_splice.py`.
- **NVIDIA's access forms.** air2nvvm addresses push constants (a 12-member block, records byte-identical to the
  driver's), the address table and storage buffers through `nv.glv.accesschain` + `nv.glv.load/store`, the latter
  on 32-bit words with the pointer arithmetic carried as a byte offset (`lowerWordAccess`).
- **Section check.** `tools/build_payload.py` refuses any NVuc whose sections differ from the driver's NVuc.

Result at the driver's real level (opt 2), CPU, n4 capture — memory instructions per kernel, ours vs driver:

| shader | instr. (ours / driver) | LDG STG / other memory ops |
|---|---|---|
| integerOracle | 136 / 136 | 1 1 / 1 1 |
| floatOracle | 56 / 48 | 1 1 / 1 1 |
| groupOracle | 40 / 48 | 0 1, LDS 3, BAR 2 / 0 1, LDS 3, STS 2, BAR 2 |
| atomicOracle | 32 / 32 | RED 2, REDUX 1 / same |
| simdOracle | 40 / 64 | 0 1, SHFL 1 / 0 1, REDUX 1 |
| textureWrite | 40 / 48 | (surface store) / same |
| specialize | 24 / 24 | 0 1 / 0 1 |

### Payload round 2 (after the n2/n3 window)

The n2 capture showed two things the first payload got wrong:

- **Compile mode.** The ICD's requests carry mode 1 (SOLID partial, its SPIR-V lowering). Copying that onto a
  fresh request built from air2nvvm's GLVC faulted on the GPU, and the same fault reproduces on the CPU with any
  GLVC, NVIDIA's own included. The hook now compiles substituted GLVCs in mode 3 (`NVG_AIR2NVVM_MODE`), keeps
  air2nvvm's `glvSOLIDVersion` after copying `dp`, and logs both modes.
- **Resource layout.** MetalTest's SPIR-V route binds a buffer it addresses directly as a storage buffer at set 0
  binding n, and only uses the u64 address table (binding 640, a uniform block) when the kernel needs raw device
  pointers. A GLVC that binds the table where the pipeline layout has storage buffers reads garbage addresses.
  `tools/build_payload.py` now reads each captured shader's SPIR-V (`tools/spv_layout.py`), passes the matching
  ABI to air2nvvm (`--ssbo n,..`, function-constant values via `--fc`), refuses any GLVC that binds something the
  layout does not have, and compiles each one on the CPU spliced with the driver's real `dp`/`cgopts`/opt level 2.

| shader | layout from its SPIR-V | air2nvvm, opt 2 (instr.) | driver (instr.) |
|---|---|---|---|
| integerOracle | ssbo 0 (read-only), ssbo 1 | 136 | 136 |
| floatOracle | ssbo 0 (read-only), ssbo 1 | 56 | 48 |
| groupOracle | ssbo 0 | 48 | 48 |
| atomicOracle | address table (ubo, 640) | 40 | 32 |
| simdOracle | ssbo 0 | 40 | 64 |
| textureWrite | storage image 480 | 40 | 48 |
| specialize | ssbo 0, function constant 0 = 37 | 24 | 24 |

Left with the driver: textureRead, argumentOracle and arrayMipOracle (bindless heap in set 2, not emitted yet),
the vertex and fragment functions (no captured layout yet; storage-buffer loads in a vertex shader also fault in
NVIDIA's compiler on the CPU). `compute.map` matches the exact SPIR-V of the capture (FNV-1a), `all.map` the same
GLVCs by entry name. `test_hook_cpu` substitutes each of the seven through the hook with compile rc=0.
