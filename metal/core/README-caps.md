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

State of the table on 24-Dec-2026 (26 ON, 4 pending, 8 off). Each ON claim carries its run in `evidence`; the
answer on a given device also depends on the driver gate.

**ON**

- `supportsFamily:MTLGPUFamilyCommon1`
- `supportsFamily:MTLGPUFamilyCommon2`
- `indirect command buffers encoded by the CPU (render + compute, executeCommandsInBuffer:withRange:, reset/copy/optimize in blit)`
- `indirect command buffers encoded by the GPU (command_buffer in shaders, ICB gpuResourceID) and executeCommandsInBuffer:indirectBuffer:`
- `supportsFamily:MTLGPUFamilyCommon3`
- `supportsFamily:MTLGPUFamilyMac2`
- `supportsFamily:MTLGPUFamilyMetal3`
- `argumentBuffersSupport=Tier2`
- `readWriteTextureSupport=Tier1`
- `readWriteTextureSupport=Tier2`
- `areProgrammableSamplePositionsSupported`
- `supportsShaderBarycentricCoordinates`
- `supportsFunctionPointers`
- `supportsFunctionPointersFromRender`
- `supportsDynamicLibraries`
- `supportsVertexAmplificationCount`
- `areRasterOrderGroupsSupported`
- `supportsRaytracing`
- `supportsFunctionPointers`
- `supportsTextureSampleCount:2`
- `supportsTextureSampleCount:4`
- `supportsTextureSampleCount:8`
- `MTLPixelFormatBC*`
- `MTLSharedEvent (in process)`
- `MTLFXSpatialScaler`
- `recommendedMaxWorkingSetSize`

**Pending** (answers NO)

- `sparseTileSizeWithTextureType`
- `newSharedEventHandle (cross process)`
- `MTLFXTemporalScaler`
- `simdgroup_matrix on tensor cores`

**Off** (never announced)

- `MTLPixelFormatASTC*`
- `sparseTextureTier2 (getTextureAccessCounters)`
- `MTLSparsePageSize16`
- `supportsFamily tile shaders / imageblocks / threadgroup memory in render passes`
- `MTLStorageModeMemoryless`
- `programmable blending ([[color(n)]] read)`
- `MTLTextureCompressionTypeLossy`
- `MTLFXTemporalScaler via DLSS`

The device logs one line per claim at creation (`NVGMetal: caps: ...`), with the reason for each NO.

## Turning a claim on

1. Run its test (`test` in the table) with NVGMetal on the RTX 5050.
2. If it passes, set `state: "on"` and `evidence` (the run) in the table, run `python3 -I metal/caps/gen_claims.py`.
3. `test_caps.c` checks the shipped table: the ON claims are listed there with their run, everything else answers the
   floor. Update that list in the same commit.

A validation run that needs a pending claim answered to run at all (MetalTest gates tests by family) sets
`NVGMETAL_PROBE_CLAIMS=FAMILY_MAC2,BC` (ids) for its own process. Probed claims answer YES only there, the log says
"NOT validated", the driver gate still applies, and OFF claims (ASTC) are refused.

For processes nobody launches by hand (WindowServer and apps in F3/F4 of a K1 validation boot), the same ids go one per
line in `NVGMetal.bundle/Contents/Resources/probe-claims.txt`. Only a validation install puts that file in the bundle;
the normal install never does. Every process that opens the device logs `caps: probe ... NOT validated
(Resources/probe-claims.txt)`. This is how F3/F4 can run before Mac2 is validated without the normal answer being YES.

## Validation on the RTX: what each claim needs (first GPU window)

Every run is on the RTX 5050 with NVGMetal (never the reference driver's plugin), 0 Xid, WindowServer unchanged. After each probe,
`/usr/bin/log show --last 5m --predicate 'eventMessage CONTAINS "NVGMetal: caps"'` must show the device's answers (all NO
except the ON claims below). The `evidence` written in the table names the run (boot, probe, output folder, PASS line).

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

### ON today, with their proof

| Claim | Run (14th K1, RTX 5050, 0 Xid) | What it proved |
|---|---|---|
| ICB | nvgm14-35: `nvgmetal_icb`, out30 = m3 f2d9e12 + runtime rt-109, `NVGMETAL_ICB PASS 39/39` | CPU-encoded render and compute ICBs replayed with pixel readback, ranges, blit reset/copy/optimize, CPU change after encode refused |
| RW_TEXTURE_TIER1 | nvgm14-44: `nvgmetal_caps`, out35 = m3 756fa4c, `section rw1 PASS 24/24` (first seen in nvgm14-32) | read_write R32Float/R32Uint/R32Sint in a kernel and R32Float in a fragment function, every texel of 32x32 compared with the CPU |
| RW_TEXTURE_TIER2 | nvgm14-44: same run, `section rw2 PASS 78/78` | read_write in a kernel of the 15 other tier 2 formats (RGBA32, RGBA16, RGBA8, R16, R8 in float/unorm, uint, sint), every texel compared |

MetalTest `read_write_texture` is still to be run as a confirmation; the probe already covers every tier 2 format and
the fragment stage texel by texel.

### Still pending, and why (state of the 14th K1)

| Claim | Missing |
|---|---|
| FAMILY_COMMON1 | `nvgmetal_present` (IOSurface import needs NVGA ≥ 0.5.6, 15th K1) and MetalTest `tests` with the probe |
| FAMILY_COMMON2 | Common1 + the indirect-draw quads pipeline (vertex section kind 0x17 in the NVuc) |
| BC | `nvgmetal_textures` created BC1 and BC7 textures but no BC texture was sampled and compared yet (`bc` section + MetalTest `formats`) |
| ARGBUF_TIER2 | `nvgmetal_args` has only run without `--tier2` (args 25/25) |
| SAMPLES_2/4/8 | `nvgmetal_caps` `msaa` was failing before the vfd fix of PR #125 (validated with render 231/231): rerun `msaa-2/4/8` |
| ICB_GPU, FAMILY_COMMON3, FAMILY_MAC2, FAMILY_METAL3 | phase 2 of ICB (VK_EXT_device_generated_commands); Metal3 also mesh shaders |

So the next window can turn on Common1 (with present), BC, Tier 2 argument buffers and MSAA; Mac2 waits for indirect
command buffers encoded by the GPU (ICB_GPU).

Evidence format of a probe (nvgmetal_caps, nvgmetal_icb...): one line per section `section <name> PASS|FAIL k/n`, last
line `NVGMETAL_<PROBE> PASS|FAIL k/n`; the claim's `evidence` is `<boot> <probe> <section(s)> <output folder> <last
line>`, for example `K1-14 nvgmetal_icb cpu-render,cpu-compute <out> NVGMETAL_ICB PASS 40/40`.

Until Mac2 is ON, F3 validation boots that run MetalTest or games use `probe-claims.txt` with `FAMILY_COMMON1
FAMILY_COMMON2 ICB_GPU FAMILY_COMMON3 BC FAMILY_MAC2` (one per line; ICB is ON already), logged as not validated.
WindowServer does not need it (next section): an F4 boot should run WindowServer with the honest answers and no
probe-claims.txt.

## What WindowServer asks NVGMetal (D8)

Static read of the dyld shared cache of the Mac's macOS 26, CPU only (archived on the Mac; its former local path is unavailable):
which `MTLDevice` selectors WindowServer, SkyLight, QuartzCore, CoreImage and MetalKit call, and what NVGMetal answers.

| Who | Asks | NVGMetal answers | Why it is honest |
|---|---|---|---|
| SkyLight (Metal or software compositor) | `isHeadless` | NO (NVGMTLDevice.m) | the RTX drives the display through NVGFB/NVGA |
| SkyLight (device of a display) | `acceleratorPort` / `registryID` | the NVGA service the device was opened on | the same accelerator that scans out the display |
| SkyLight (device list) | `isLowPower` (YES devices are dropped when another exists) | NO | discrete GPU |
| new_compositor | `isRemovable`, `name`, `registryID` | NO, the RTX's name (nvg_device_caps), the accelerator's IORegistry entry | the device the port opened |
| new_compositor (SPI) | `supportsMemorylessRenderTargets`, `supportsYCBCRFormats12`, `supportPriorityBand`, `peerGroupID`, `maxTextureWidth2D/Height2D` | NO, NO, NO, 0, maxImageDimension2D (NVGMTLDevice.m) | reviewed by the integrator: memoryless claim OFF, only 8-bit YCbCr planes imported, no priority bands, one GPU, the driver's 2D limit |
| new_compositor (SPI and base class) | `recommendedMaxWorkingSetSize`, `compilerPropagatesThreadPriority:` | device-local bytes (NVGMTLDevice.m); Apple's base class | the RTX's VRAM |
| QuartzCore | `supportsFamily:` with Apple families only | NO (no claim: never) | not an Apple GPU, same as AMD/Intel Macs |
| CoreImage | `supportsFamily:Mac2` together with `supportsFunctionPointers`, only to pick its uber shader | NO (pending) | CoreImage falls back to its per-filter kernels |

Neither WindowServer nor SkyLight calls `supportsFamily:` or `supportsFeatureSet:`, so no pending family can make
WindowServer drop the device; what decides is `isHeadless` = NO, `isLowPower` = NO and the accelerator port.

To see what the compositor really asks on a K1 boot, every P6 answer given in WindowServer (`NVGMTLIsCompositor()`) is
logged once per selector and argument:

    log show --last boot --predicate 'process == "WindowServer" AND eventMessage CONTAINS "NVGMetal: ws caps"'

## MTLDeviceSPI (19th K1)

MTLAddDevice asserts `[newDevice conformsToProtocol:@protocol(MTLDeviceSPI)]` (line 1055 of its assertions); NVGMTLDevice
gets the protocol in `+load` (NVGMTLDevice.m). Of its 561 required methods, 10 were answered by nobody in the class chain
(Mac census archived on the Mac; its former local path is unavailable, none of them called on the device by WindowServer, SkyLight,
QuartzCore, AppKit, CoreImage, MetalKit or CoreGraphics). `NVGMTLSPI.m` answers them honestly or refuses:
`supportsSampleCount:` = `supportsTextureSampleCount:` (NVGMTLCaps.m, nvg_caps); `single/half/doubleFPConfig` = 0 (no
float behaviour validated on the GPU yet); `metalAssertionsEnabled` keeps what is set, default NO; the
`maxCount:` ICB constructor is the public one; GPU-encoded ICB encoders and visible/intersection function tables return
nil with the reason logged once. `check_frontal_caps.py` fails if one of them stops being defined.

## Tests

`metal/core/test_pkg_caps.sh` (run by `test_core.sh` and the CI): generator in sync, table rules, the frontal lint
(`check_frontal_caps.py`: every capability selector of NVGMTLDevice answers NO, through nvg_caps, or with a reviewed
reason; P6 selectors only in NVGMTLCaps.m; no selector defined twice), `test_caps.c` on synthetic devices (shipped
table, every claim forced on, driver gates one by one, 20 000 random tables, probes) and on lavapipe under the
validation layer (the announced maxBufferLength is a buffer the driver accepts).
