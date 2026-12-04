# S3 probe: pipeline and shader binaries of the proprietary ICD

Question (metal/docs/09 §2, CONTRACT §8): does NVIDIA's ICD export binaries through `VK_KHR_pipeline_binary` and
`VK_EXT_shader_object`, take them back without compiling, and what is inside them (GLVC, NVuc, ELF, the SPIR-V)?
If a binary carries the NVuc and the driver re-imports it with no SPIR-V module, air2nvvm's own NVuc can reach the
GPU through the public API, with no SPIR-V lowering and no interposer at pipeline creation.

- `pb.comp` / `pb_spv.h`: `d[g] = g*mul + add` (push constants), 64 threads; `gen_pb_spv.sh` regenerates the header
  in the cloud (no glslang on the Mac).
- `test_pipeline_binary.c`: phases P0..P5 (see its header). Every dispatch checks all 4096 words; every binary given
  back is one this driver exported, except P5's file.
- `tex.comp` (P6): texel buffers at bindings 0, 2, 5 and a storage image at 3 of a sparse set; under the hook with
  LOWERDUMP it gives the second pipeline layout that the open w28 rule needs (binding parity and bank slot disagree).
- `build_macos.sh`, `pb-run.sh TAG [SECONDS]`: three processes (a, b with no SPIR-V module, c cross-process from a's
  binary) under the guard of `s146/rt-probe-run.sh`; `PB_HOOK=1` adds the air2nvvm hook in capture mode, so the
  driver's NVuc of the same shader sits next to the blobs and the log counts SPIR-V lowerings per process.

Cloud self-test against lavapipe (no pipeline binaries there; P1, P4 and P6 only):
`NVG_PB_ANY_DEVICE=1 ./test_pipeline_binary /opt/lavapipe/libvulkan_lvp.so` → P1 4096/4096, P4 SPIR-V and binary
4096/4096, P6 four outputs 4096/4096, PB PASS.
