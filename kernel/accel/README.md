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
