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

The state of each claim is in `metal/caps/nvgmetal-caps.json`.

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

## Current state

The table in `metal/caps/nvgmetal-caps.json` is the only source of truth: each claim carries its state (`on`, `off`,
`pending`), its test and its evidence.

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
