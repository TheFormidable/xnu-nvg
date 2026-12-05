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
| Common3 | FAMILY_COMMON3, needs Common2 | (its test) | NO |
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

## Tests

`metal/core/test_pkg_caps.sh` (run by `test_core.sh` and the CI): generator in sync, table rules, the frontal lint
(`check_frontal_caps.py`: every capability selector of NVGMTLDevice answers NO, through nvg_caps, or with a reviewed
reason; P6 selectors only in NVGMTLCaps.m; no selector defined twice), `test_caps.c` on synthetic devices (shipped
table, every claim forced on, driver gates one by one, 20 000 random tables, probes) and on lavapipe under the
validation layer (the announced maxBufferLength is a buffer the driver accepts).
