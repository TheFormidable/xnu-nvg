# air2nvvm on the proprietary backend: the GLV interposer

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
3. **all**: also `testVert` and `testFrag` (`all.map`).

NVIDIA's disk shader cache points at a directory of each run, so a substituted NVuc is never served to an ordinary
run. `payload/` holds the GLVCs packed by `air2nvvm` and `tools/air2glvc.py` from the MetalTest AIR fixtures
(compiled by Apple's Metal toolchain); the reflection JSON sits next to each GLVC.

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
