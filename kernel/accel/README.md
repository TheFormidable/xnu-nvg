# NVGAccelerator (NVGA)

The IOAccelerator of xnu-nvg: what WindowServer, IOSurface and Metal.framework open for the card, on top of NVGRM (NVIDIA's RM, 620.85.02)
and NVGDisplay (NVIDIA's NVKMS). It drives the accelerated desktop on the RTX 5050 (published to WindowServer,
with NVGMetal as Metal plugin). State: [README](../../README.md); missing: [PENDIENTES](../../docs/PENDIENTES.md). The phase
documents of early December (A0 to A8) are archived in 2508c38b:docs/historico/diseno.

| path | what |
|---|---|
| `2508c38b:docs/historico/diseno/NVGA-0-contrato-y-diseno.md` | the contract macOS asks of an accelerator, decisions D-A1..D-A11, phases A0-A6 |
| `include/nvga_abi.h` | vendor user-client types and records (`0x4E47xxxx`) |
| `src/nvga_core.{h,c}` | surfaces in VRAM, exports and grants, write holds, coherence, eviction, flip queue |
| `host/run_host.sh` | host test under ASan and UBSan (CI) |
| `tools/kc_vtables.py`, `tools/iofam_contract.py` | interoperability table of IOAcceleratorFamily2 from a Mac's own kernel collections |
| `interop/iofam2-25G342.json` | that table for macOS 26.7.3 (25G342), IOAcceleratorFamily2 487.4.4 |
| `2508c38b:docs/historico/diseno/NVGA-A2-capa-familia.md` | phase A2: superclasses, pure-slot names, the generator, the vtable check, the two unnamed slots |
| `tools/gen_family_headers.py` | table -> `kext/gen/iofam2_<build>.h` (slot order, sizes, family overrides, private-slot forwarders) |
| `tools/check_vtable_obj.py` | reads `__ZTV<class>` relocations of a Mach-O object and compares every slot with the table |
| `2508c38b:docs/historico/diseno/NVGA-A3-rm.md` | phase A3: the RM backend on NVGRM, its cloud test, NVGAControl (A3a) and `nvga_ctl` |
| `rm/` | A3: `nvga_rm.c` (the nvga core's backend on NVGRM's RM ops), `nvg_rm_ptrs.h` (NVGRM's table), `host/` (cloud test) |
| `control/` | A3a: NVGAControl.kext (Boot KC, injected from the K1 stick), `nvga_ctl`, `build_kext.sh` (Mac) |
| `kext/` | NVGAccelerator.kext A2: classes, probe gates, Info.plist, `build_kext.sh` (Mac), `host_check.sh` (CI) |

## Family layout per macOS release

Read on 1-ene-2027 with `tools/kdk_fetch.sh` from each release's Kernel Debug Kit and compared with the 24H241 layer
(`tools/compare_tables.py --strict`). Tables only: NVGA has not been loaded on any release marked "table".

| macOS | build | IOAcceleratorFamily2 layout against 24H241 | state |
|---|---|---|---|
| 13 Ventura | 22H722 | the same: classes, sizes, slots, pure-slot names, family fields | table |
| 14 Sonoma | 23J643 | the same | table |
| 15 Sequoia, 26 Tahoe | 24H241, 25G450 | the layer in use (`interop/`) | runs |
| 27 | 26C60 (the xnu of 26C62, 27.3), 26C91 | the same classes, sizes, slots and family fields; the kit has no AMD or Intel drivers to name the pure slots from. 26C60: the 31 raw-offset witnesses are there too, and no public kernel symbol of 26.7.3 is gone (see [MACOS-27](../../docs/MACOS-27.md)) | table |
| 12 Monterey | 21G217 (12.6.1) | no kit on the mirror: read with `kdk_contract.py --no-dwarf` from the restore image's x86_64 kernel and kexts (`interop/iofam2-21G217.json`, `KEXTS=1 metal/shader/metallib_apple.sh 12 DIR`). The same classes, sizes, slots and family fields; one slot differs, `IOAccelMemoryMap` 50 is reserved in 12 (`getAssignedGPUVirtualAddressLength` later), which NVGA neither overrides nor calls. The layout guard (`check_witness.py` with `witness_25G450.h`) finds 19 of the 31 byte witnesses: the other 12 are to be read one by one before NVGA loads on 12 (in several the same offset shows up with another register) | table |
| 10.11 to 10.14 | 15G31 to 18G103 | another layout: all 24 classes differ in size or slots | out of plan |

So one family layer serves 13 to 27, and no header per release is needed there. Outside the family (kernel KPI,
IOGraphicsFamily, WindowServer, Metal) nothing is claimed here. The 10.11 to 10.14 row compares class sizes and slot
counts with the tables in `build/legacy/era-headers` of an older tree of ours.
