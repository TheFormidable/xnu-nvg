# NVGAccelerator (NVGA)

The IOAccelerator of xnu-nvg: what WindowServer, IOSurface and Metal.framework open for the card, replacing the
fork's NVAccel.kext on top of NVGRM (NVIDIA's RM 620.70.06) and NVGDisplay (NVIDIA's NVKMS). Phase A0: design,
user-client ABI, the core state machines and their host test. Nothing here is built as a kext or loaded yet.

| path | what |
|---|---|
| `docs/NVGA-0-contrato-y-diseno.md` | the contract macOS asks of an accelerator, decisions D-A1..D-A11, phases A0-A6 |
| `include/nvga_abi.h` | vendor user-client types and records (`0x4E47xxxx`) |
| `src/nvga_core.{h,c}` | surfaces in VRAM, exports and grants, write holds, coherence, eviction, flip queue |
| `host/run_host.sh` | host test under ASan and UBSan (CI) |
| `tools/kc_vtables.py`, `tools/iofam_contract.py` | interoperability table of IOAcceleratorFamily2 from a Mac's own kernel collections |
| `interop/iofam2-25G342.json` | that table for macOS 26.7.3 (25G342), IOAcceleratorFamily2 487.4.4 |
