# NVGMetal package P6: capabilities (nvg_caps)

What NVGMetal's `MTLDevice` announces about families, tiers, sample counts, compressed formats and buffer length.
Rule (Isaac): nothing is announced that was not validated on the RTX with NVGMetal; ASTC is absent, BC1–BC7 is the
compressed path.

## How an answer is made

`answer = claim state is ON (table) AND every claim it needs passes AND driver gate on nvg_device_caps passes`

- **Table**: `metal/caps/nvgmetal-caps.json`. Claims with a `frontal` id are the ones the device reads;
  `metal/caps/gen_claims.py` writes them into `metal/core/nvg_caps_claims.h` (never edit by hand). `check_caps.py`
  enforces: ON only with an `evidence` run, absent only OFF, a claim ON needs its `needs` ON.
- **Driver gate** (`nvg_caps.c`): what the VkDevice that `nvg_device_create` made really has.

| Selector | Claim(s) | Driver gate | Today |
|---|---|---|---|
| `supportsFamily:` Common1 | FAMILY_COMMON1 | Vulkan 1.3 | NO (pending) |
| Common2 | FAMILY_COMMON2, needs Common1 | drawIndirectFirstInstance | NO |
| Common3 | FAMILY_COMMON3, needs Common2 + ICB + ICB_GPU | (its test) | NO |
| (part of Common3) | ICB: indirect command buffers encoded by the CPU | (its test) | NO (pending) |
| (part of Common3) | ICB_GPU: encoded by the GPU + executeCommandsInBuffer:indirectBuffer:, needs ICB | (its test; the table requires VK_EXT_device_generated_commands) | NO (pending) |
| Mac2 (also Mac1, MacCatalyst1/2) | FAMILY_MAC2, needs Common3 + BC | (its test) | NO |
| Metal3 | FAMILY_METAL3, needs Mac2 | nvg_device does not enable VK_EXT_mesh_shader | NO |
| Apple1–10, Metal4, others | none | never | NO |
| `argumentBuffersSupport` | ARGBUF_TIER2 | update-after-bind limits of the set 2 heap | Tier1 (floor) |
| `readWriteTextureSupport` | RW_TEXTURE_TIER1, RW_TEXTURE_TIER2 (needs Tier1) | fragmentStoresAndAtomics, storage read/write without format | None |
| `supportsTextureSampleCount:` | 1 always; SAMPLES_2/4/8 | the count in framebuffer color, depth, stencil and sampled color, depth counts | only 1 |
| `supportsBCTextureCompression` | BC | textureCompressionBC + measured BC format features (nvg_rules) | NO (pending) |
| ASTC | ASTC (off, absent) | never: no ASTC decoder | NO |
| `maxBufferLength` | not a claim | least of maxBufferSize, maxMemoryAllocationSize, Private and Shared heaps | driver's number |

The device logs one line per claim at creation (`NVGMetal: caps: ...`), with the reason for each NO.

## Turning a claim on

1. Run its test (`test` in the table) with NVGMetal on the RTX 5050.
2. If it passes, set `state: "on"` and `evidence` (the run) in the table, run `python3 -I metal/caps/gen_claims.py`.
3. `test_caps.c` checks the shipped table answers the floor: update its expectation in the same commit.

A validation run that needs a pending claim answered to run at all (MetalTest gates tests by family) sets
`NVGMETAL_PROBE_CLAIMS=FAMILY_MAC2,BC` (ids) for its own process. Probed claims answer YES only there, the log says
"NOT validated", the driver gate still applies, and OFF claims (ASTC) are refused.

For processes nobody launches by hand (WindowServer and apps in F3/F4 of a K1 validation boot), the same ids go one per
line in `NVGMetal.bundle/Contents/Resources/probe-claims.txt`. Only a validation install puts that file in the bundle;
the normal install never does. Every process that opens the device logs `caps: probe ... NOT validated
(Resources/probe-claims.txt)`. This is how F3/F4 can run before Mac2 is validated without the normal answer being YES.

## Validation on the RTX: what each claim needs (first GPU window)

Every run is on the RTX 5050 with NVGMetal (never the fork's plugin), 0 Xid, WindowServer unchanged. After each probe,
`/usr/bin/log show --last 5m --predicate 'eventMessage CONTAINS "NVGMetal: caps"'` must show the device's answers (all NO
in a normal run). The `evidence` written in the table names the run (boot, probe, output folder, PASS line).

| Claim | Runs that must PASS | Ready for the 1st window? |
|---|---|---|
| FAMILY_COMMON1 | `nvgmetal_compute`, `nvgmetal_render`, `nvgmetal_textures` (without `bc`), `nvgmetal_sync`, `nvgmetal_present`; then MetalTest `tests` with `NVGMETAL_PROBE_CLAIMS=FAMILY_COMMON1`, no failure caused by NVGMetal | yes |
| BC | `nvgmetal_textures` section `bc` (BC1, BC7) + MetalTest `formats` with the 15 BC formats sampled and filtered | yes |
| ARGBUF_TIER2 | `nvgmetal_args --tier2` (section `tier2`) + MetalTest `argument_buffer_texture_sampler` | yes |
| FAMILY_COMMON2 | Common1 + `nvgmetal_args` section `indirect` (indirect dispatch) + indirect draws (`nvgmetal_caps` section `indirect-draw`) + MetalTest `tests` with the probe | yes, with `nvgmetal_caps` |
| SAMPLES_2/4/8 | `nvgmetal_caps` section `msaa` (render at N samples, resolve, compare with the CPU) + MetalTest `msaa` | yes, with `nvgmetal_caps` |
| RW_TEXTURE_TIER1 | `nvgmetal_caps` section `rw1` (read_write R32Float/R32Uint/R32Sint in compute and fragment) + MetalTest `read_write_texture` | yes, with `nvgmetal_caps` |
| RW_TEXTURE_TIER2 | Tier 1 + `nvgmetal_caps` section `rw2` (RGBA8Unorm, RGBA16Float, RGBA32Float, RGBA32Uint ... read_write) | yes, with `nvgmetal_caps` |
| ICB | `nvgmetal_icb` sections of CPU encoding (render and compute ICBs, executeCommandsInBuffer:withRange:, reset/copy/optimize) + MetalTest ICB tests | when the ICB thread's phase 1 lands |
| ICB_GPU | `nvgmetal_icb` sections of GPU encoding (command_buffer in a kernel, ICB gpuResourceID) and of executeCommandsInBuffer:indirectBuffer: | **no**: phase 2 (VK_EXT_device_generated_commands + air2nvvm) |
| FAMILY_COMMON3 | Common2 + ICB + ICB_GPU. Apple's family queries on a Mac2 device answer familySupportsGFXIndirectCommandBuffers and familySupportsCMPIndirectCommandBuffers = 1 and have no separate query for GPU encoding or the GPU-read range, so an app on Common3 may use both | **no** until ICB_GPU |
| FAMILY_MAC2 | Common3 + BC + MetalTest `tests` with the probe set | **no** until Common3 |
| FAMILY_METAL3 | Mac2 + mesh shaders (needs VK_EXT_mesh_shader enabled in nvg_device) | no |

So after the first window Common1, Common2, BC, Tier 2 argument buffers, MSAA and read-write textures can be ON; Mac2
waits for indirect command buffers encoded by the CPU and by the GPU (ICB, ICB_GPU).

Evidence format of a probe (nvgmetal_caps, nvgmetal_icb...): one line per section `section <name> PASS|FAIL k/n`, last
line `NVGMETAL_<PROBE> PASS|FAIL k/n`; the claim's `evidence` is `<boot> <probe> <section(s)> <output folder> <last
line>`, for example `K1-14 nvgmetal_icb cpu-render,cpu-compute ~/nullmoth-claude/k1/<out> NVGMETAL_ICB PASS 40/40`.

Until Mac2 is ON, F3/F4 validation boots use `probe-claims.txt` with `FAMILY_COMMON1 FAMILY_COMMON2 ICB ICB_GPU
FAMILY_COMMON3 BC FAMILY_MAC2` (one per line), logged as not validated.

## Tests

`metal/core/test_pkg_caps.sh` (run by `test_core.sh` and the CI): generator in sync, table rules, the frontal lint
(`check_frontal_caps.py`: every capability selector of NVGMTLDevice answers NO, through nvg_caps, or with a reviewed
reason; P6 selectors only in NVGMTLCaps.m; no selector defined twice), `test_caps.c` on synthetic devices (shipped
table, every claim forced on, driver gates one by one, 20 000 random tables, probes) and on lavapipe under the
validation layer (the announced maxBufferLength is a buffer the driver accepts).
