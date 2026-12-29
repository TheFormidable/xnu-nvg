# S3 probe: pipeline and shader binaries of the proprietary ICD

> **Nota (24-dic-2026):** la refactorización movió ficheros. `air2nvvm.cpp` se troceó en `shader/nvvm_graphics/air2nvvm/src/`, las carpetas `s145`–`s148` se retiraron (lo vivo en `native/ngx/`, `native/inproc/cubin/`, `tools/cuinit/`) y las sondas Python de la raíz se borraron. Las rutas antiguas que siguen aquí son historia.

Question (metal/docs/09 §2, CONTRACT §8): does NVIDIA's ICD export binaries through `VK_KHR_pipeline_binary` and
`VK_EXT_shader_object`, take them back without compiling, and what is inside them (GLVC, NVuc, ELF, the SPIR-V)?
If a binary carries the NVuc and the driver re-imports it with no SPIR-V module, air2nvvm's own NVuc can reach the
GPU through the public API, with no SPIR-V lowering and no interposer at pipeline creation.

- `pb.comp` / `pb_spv.h`: `d[g] = g*mul + add` (push constants), 64 threads; `gen_pb_spv.sh` regenerates the header
  in the cloud (no glslang on the Mac).
- `test_pipeline_binary.c`: phases P0..P5 (see its header). Every dispatch checks all 4096 words; every binary given
  back is one this driver exported, except P5's file.
- `tex.comp` (P6): texel buffers at bindings 0, 2, 5 and a storage image at 3 of a sparse set; under the hook with
  LOWERDUMP it gives a second pipeline layout. In compute these resources went to the heap (kind 0x30), so it did not
  separate the two w28 hypotheses, but it showed that the kind and slot words are per stage and w41/w44 belong to the
  whole layout (CONTRACT §11j).
- `build_macos.sh`, `pb-run.sh TAG [SECONDS]`: three processes (a, b with no SPIR-V module, c cross-process from a's
  binary) under the guard of `tools/cuinit/rt-probe-run.sh`; `PB_HOOK=1` adds the air2nvvm hook in capture mode, so the
  driver's NVuc of the same shader sits next to the blobs and the log counts SPIR-V lowerings per process.

Cloud self-test against lavapipe (no pipeline binaries there; P1, P4 and P6 only):
`NVG_PB_ANY_DEVICE=1 ./test_pipeline_binary /opt/lavapipe/libvulkan_lvp.so` → P1 4096/4096, P4 SPIR-V and binary
4096/4096, P6 four outputs 4096/4096, PB PASS.

## pb2 (2026-12-04, RTX 5050, guard clean)

- `CompressedData=1`, one binary per compute pipeline, key 20 bytes. Blob = u32 uncompressed size + a zstd frame.
  Inflated (15960 bytes): `NVDANVVM`, the NVuc in its normalized form (section pointers as offsets, identical to the
  hook's capture after `nvuc.py norm`), a 640-byte state block, the GLVC's YAML with every key replaced by a 64-bit
  hash, the GLVC's record tables (byte-identical), bitcode and a string table. Two exports of the same pipeline in
  different processes differ in 2 bytes (at 0x5a8, apparently the compile time).
- Re-import works in the same process with and without the SPIR-V module (P2, P3) and from a new process with no
  SPIR-V module (P5): 4096/4096, pipeline creation 0.04-0.15 ms against 110-170 ms from SPIR-V, and the hook saw 0
  SPIR-V lowerings in that process. Shader objects export 6812 bytes (UUID, version, the same 8-byte key prefix) and
  re-import as well (P4).
- Next (pb3, `pb-inject-run.sh`): air2nvvm's own NVuc in such a binary. `payload/inj.ll` is a hand-written AIR
  kernel (`d[g] = g*q[0] + q[1] + 100000`), `build_inj_glvc.sh` turns it into `payload/inj.glvc` through air2nvvm
  (16 instructions on the CPU), `inj.comp` is the same kernel in MetalTest's SPIR-V ABI without the + 100000. The
  hook substitutes our GLVC once (process d), the binary exported from that pipeline is then created again with no
  SPIR-V, no compiler and no hook (process e): g*3 + 100001 proves that our code ran.

## pb3 (2026-12-04, guard clean): air2nvvm's NVuc through the public API

- f (driver, no hook): P7 g*3 + 1, exports f/inj-0 (8144 bytes). d (hook substitutes payload/inj.glvc):
  `SUBSTITUTE ... records(26 words)`, P7 g*3 + 100001 4096/4096, exports d/inj-0 (8035 bytes) whose NVuc is
  air2nvvm's (byte-identical to the hook's capture, normalized). e (no hook, no SPIR-V module, new process): P8 from
  d/inj-0 in 0.141 ms, g*3 + 100001 4096/4096, 0 lowerings. g: P8 from f/inj-0, g*3 + 1.
- d's blob carries air2nvvm's NVuc but the driver's own lowered GLVC in the tail (its tables are the ICD's): the
  driver serializes what it lowered from the SPIR-V, plus the NVuc the compile returned. The state blocks of f and d
  differ only in the u32 words at 0x50, 0x64, 0x68, the 8-byte value at 0x2a8 (not FNV/xxHash/SHA of any part
  tried) with the 2 bytes after it, and the two tail lengths at 0x2d0/0x2e0.
- Next (pb4, `pb-blob-run.sh`): blobs composed offline (`tools/pb_blob.py`, `payload/blobs/`), to learn which parts
  the driver uses on import.

## pb4 and pb5 (2026-12-04): blobs composed offline

pb4 (`pb-blob-run.sh pb4`, guard clean): every blob composed from pb3's two exports is accepted with no SPIR-V module
and runs the NVuc it carries (x1, x2, x4 +100000; x6 +0; 4096/4096; 0.13-0.15 ms). The driver does not recompile
from the tail and does not check the value at state+0x2a8. pb5 (`payload/blobs/README.md`) asks what else the
state and the tail must hold: `pb-blob-run.sh pb5 60 y1:100000 y2:100000 y3:100000 y4:100000`.

## pb8: the state block of kernels pb2-pb7 never had

`pb-states-run.sh TAG` runs the probe's P9 alone: s1-s4.comp (threadgroup memory of 256 B and of 16 KiB with a
barrier, a subgroup broadcast, local size 8x4x2), all with inj.comp's interface, from SPIR-V with CAPTURE_DATA, each
dispatched, checked and exported. In the cloud the exports say which state words follow threadgroup memory,
subgroups and a 3-D local size, and which NVuc sections carry them (MetalTest's NVuc show kind 24 with threadgroup
memory and 23/55/58/83 with subgroup operations). Until then `native/inproc/nvg_s3_blob.c` refuses any NVuc with a
section kind no export has shown.

## pb19: keys donated by the driver (option (a) of metal/docs/03, pending Isaac's decision)

The driver takes a binary only with a key it made (pb7 w3, pb11), but one key per stage slot carries any content
(pb13), and several binaries share it (pb18). `native/inproc/nvg_s3_keys.c` gets those keys once per device: a
trivial compute pipeline and a trivial vertex+fragment pipeline (`nvg_s3_donor_spv.h`, from
`native/inproc/gen_s3_donor_spv.sh`) with CAPTURE_DATA, their binaries exported, never run; only the 20-byte keys are
kept, filed by slot and checked, and saved with the driver's global key so another driver makes the file stale.
`pb-donor-run.sh pb19 60`: d1 donates and runs m1/m2 (m2 entirely air2nvvm, +200000) with the donor compute key;
d2 and d3 read d1's file in other processes (hp graphics pair; m2 then m1); d4 donates again to see whether the keys
are the same bytes. After a reboot, `pb-donor-run.sh pb19b 60 runs/pb19/d1/donor.keys` adds d5: keys of another boot.

pb19 (2026-12-04 05:00Z, guard clean, no crash): the donation works (114 ms, three keys, the same bytes in a second
process: deterministic) and donor.keys reads back in other processes, but every binary given a donor key fails at
pipeline creation with VK_PIPELINE_COMPILE_REQUIRED (m1, m2 and hp). The global key is f057c96f72d63777 as in every
run since pb2. pb13's shared keys (k1/k2) all came from kernels with inj.comp's layout, so the key follows the
pipeline's create info (layout, and for graphics probably the state), not the shader.
pb20 (`pb-donor-run.sh --like pb20 60`): nvg_s3_keys_donate_like donates with the target's own create info, the donor
shaders as its stages; e0 control (m2 with x1's key), e1 compute, e2 graphics, e3/e4 those keys in other processes.

pb20 (2026-12-04 05:04Z, guard clean): compute takes a key donated with its own layout (e1: m1 and m2 4096/4096,
donate_like 5 ms; e3: that key read in another process PASS; e0 control PASS). Such a key keeps the donor's first 8
bytes and changes the next 8 with the layout (1679960d9f35de38 1f20deed.. empty layout, ..1dacd7e7.. inj's layout).
Graphics still refuses (e2, e4): with hp's own create info the donor stage keys come out the same as with the
built-in one, so the render pass and viewport are not in them, and something else in a graphics key must match.
pb21 (`pb-gkey-run.sh pb21 60`): keys of hp's create info with hp's own shaders, with one of them changed (same
interface or the donor's), and with one slot donated at a time.

pb21 (2026-12-04 05:08Z, guard clean, launched by the Mac itself): hp takes a vertex key made with any vertex shader
(h2 gv2, h4 the donor) and any fragment key (h1 gf2, h6 the donor), but not a vertex key made next to a fragment
shader of another interface (h3 gv+df, h5 dv+df: the donor fragment reads no gl_FragCoord). The vertex key's first 8
bytes follow the vertex code (8fc84c3e.. gv, d38cdc45.. gv2, 47d1e14a.. donor) and do not matter; its next 8 bytes
follow the fragment shader's interface (gv with gf or gf2: be8f076d..; with df: 3d9a01c6..). So a graphics donation
needs a fragment shader with the consumer's interface.
pb22 (`pb-gkey-run.sh --varyings pb22 60`): the same with varyings (g3.vert/g3.frag: a vec2 and a flat uint, plus
gl_FragCoord) and interface twins (tv.vert, tf.frag: the same declarations, trivial code): does a donor vertex with
tf give a key the pair takes, and does the fragment key follow the vertex outputs?

pb22 (2026-12-04 05:11Z, guard clean): the g3 pair draws 4096/4096 from SPIR-V and from its binaries (r0, r1). Any
fragment key works (r4, r5, r6), but no donated vertex key does: dv+tf gives the very key dv+df gives (r2 = r3), since
tf's reads (k*0, uv.x*0, gl_FragCoord.x*0) fold away; tv+tf (r7) and dv+tf (r8) fail too. So the vertex key follows
what the fragment shader really reads after optimization, not its declarations.
pb23 (`pb-gkey-run.sh --live pb23 60`): tf2 reads exactly g3.frag's components live, tf3 one more (uv.y).

pb23 (2026-12-04 05:12Z, guard clean): a fragment that reads, live, exactly g3.frag's components gives a vertex key
the pair takes, with the donor vertex (s1, s4) or a twin vertex (s3); g3v+tf2 gives g3v+g3f's very key (s5). One
component more (tf3, uv.y) and it is refused (s2). The fragment key never matters.
pb24 (`pb-gkey-run.sh --twin pb24 60`): twins generated from the interface alone by `native/inproc/nvg_s3_twin.c`
(SPIR-V 1.0, every read component xored into one output; host test in native/tests/test_s3_blob.sh, spirv-val clean): t1/t2
tw3 on the g3 pair, t3/t4 twg on hp, t5 tw3 on hp (the wrong twin, which must be refused).

pb24 (2026-12-04 05:17Z, guard clean): the generated twins give, byte for byte, the keys of the hand-written ones
(t1 = pb23's dv+tf2, t3 = pb21's dv+gf), both pairs draw 4096/4096 with keys made only from the donor vertex and the
twin (t1-t4), and the wrong twin is refused (t5). Graphics keys can be donated from an interface alone.

pb25 (`pb-gkey-run.sh --a3 pb25 60`, `payload/blobs/make_a.sh`): S3 graphics end to end. payload/a3.ll is a Metal
vertex/fragment pair written as AIR (g3's interface); air2nvvm, air2glvc and NVIDIA's compiler on the CPU make its
NVuc (splice of dp, cgopts, local and records from the CPU lowering of g3.vert/g3.frag; not opt, which the CPU
lowering leaves at NONE: with it the vertex NVuc grew a section kind 67 nvg_s3_blob refuses), nvg_s3_blob wraps them;
air2nvvm's reflection gives the twin (a3.twin = tw3's spec). a0 must be refused (placeholder keys), a1 (twin from the
reflection) and a2 (tw3) must draw 4096/4096.

pb25 (2026-12-04 05:23Z, guard clean): a0 refused (placeholder keys), a1 (twin from air2nvvm's reflection) and a2
(tw3) PASS 4096/4096 with the same keys byte for byte. S3 graphics end to end: a Metal pair as AIR, NVuc made in the
cloud, keys donated on the GPU with the donor vertex and the generated twin; no SPIR-V of the shaders, no hook.

pb26 (`pb-gkey-run.sh --api pb26 60`, which runs pb-api-run.sh: new rounds are modes of the scripts the Mac's allow rule lists, Isaac 2026-12-04): `native/inproc/nvg_s3_pipeline.c`, the S3 entry points for NVGMetal (NVuc in,
VkPipeline out; keys donated with the pipeline's own create info, the graphics ones with the twin of the fragment's
reflection, and cached per shape: layout, render pass and subpass, twin). P15 takes the NVuc back out of pb18's m1/m2
and pb25's a3 blobs: c1 compute (two kernels, one donation), g1 graphics twice (one donation).
Result (2026-12-04 05:29Z, rc 0, guard clean): PB PASS on both. g1: pipeline 0 in 111 ms with one donation, pipeline 1
in 0.05 ms reusing it, both draw 4096/4096. c1: both kernels 4096/4096 but two donations: the probe makes the layout
again for each kernel, and the cache compared layouts by handle.

pb27 (`pb-gkey-run.sh --kcache pb27 60`; after a reboot `pb-gkey-run.sh --kcache pb27b 60 runs/pb27/s3keys.bin`): S3's
production cache (Isaac, 2026-12-04 05:28Z: option A with a persistent cache per interface, layout, GPU and driver
version). `native/inproc/nvg_s3_keycache.c` files keys under (kind, layout id, twin id) with the layout id hashed from the
create infos (so c1's two equal layouts share a donation) and the twin id from the canonical twin (equivalent fragment
interfaces share one), in a file tied to vendor, device, driver version, pipelineCacheUUID and the global key; a cached
key the driver refuses is donated again (refusals counted). c1 and g1 on an empty runs/TAG/s3keys.bin must show one
donation each; c2 and g2, new processes, none (loaded 2, refusals 0). With the earlier file after a reboot: no donation
and no refusal means the keys survive a reboot.
Result (2026-12-04 05:36Z, rc 0, guard clean, probe b4ab7a04): as expected. c1: m1 107.6 ms, m2 0.05 ms, 1 donation (the
layout id joins the two layouts pb26 split); g1: 114 ms then 0.09 ms, 1 donation; c2 (new process, loaded 2): 0.12 and
0.06 ms, no donation; g2: 0.56 and 0.05 ms, no donation; no refusal anywhere, all 4096/4096, save_status 0. s3keys.bin
240 bytes (2ead2b55b54c0e09), kept for pb27b; the Mac's current boot is 2026-12-03 22:27:57.

pb28 (`pb-gkey-run.sh --calc pb28 60`): the GLVC computed with no GLVC of the driver, i.e. without SPIR-V anywhere in the
shader's compile. The CPU lowering (what make_a.sh spliced for a3) leaves the device keys of dp and cgopts at zero and
picks NVVM_VERTEX_MODE_SINGLE; the Mac's own captures (interpose/dp-templates, dp_template.py apply) carry the real
device values and NVVM_VERTEX_MODE_AB. a3t: a3's AIR with the template's dp/cgopts. The fragment NVuc comes out byte
for byte a3's (the blob is identical); the vertex shader becomes AB, with the clip-space cull test (CSMTEST, the W
scale factors) the driver puts in its own vertex shaders. g1 on a3t with a3.twin: must draw 4096/4096.
Result (2026-12-04 05:42Z, 22cd4bb, rc 0, guard clean): PB PASS. g1 on a3t: pipeline 0 in 113 ms, pipeline 1 in 0.05 ms,
both 4096/4096, 1 donation, 0 refusals. A GLVC computed from the device template alone (no GLVC of the driver, no
SPIR-V of the shader) gives a graphics pair that draws right, with the vertex shader in the driver's own AB mode.

pb29 (`pb-blob-run.sh pb29 60 tg0:0:s1 tg1:0:s1 tg2:0:s1`; blobs by payload/blobs/make_tg.sh): threadgroup memory whose
record words come from no GLVC of the driver, and Metal's 16/8-bit threadgroup stores. air2nvvm now retypes a
threadgroup block with a store narrower than an aligned word to [N x i16] / [N x i8] and reaches it with NVIDIA's own
16/8-bit shared forms (accesschain._p3_i16..., load_i16_p3_i, store_p3_i8_i: what its lowering of GLSL shared
uint16_t / uint8_t / float16_t arrays gives), so a sub-word store is STS.U16 / STS.U8, never a read-modify-write of a
word another thread writes. The two words the ICD resolves for a shared array (31 and 26, until now copied from the
driver's GLVC) are written by glvc_splice.own_shared_words: on the CPU word 31 is the element stride the compiler
addresses by and word 26 must stay 4 (2 or 1 sends the array to global memory). tg0 32-bit words (STS [l.X4]), tg1
ushort (STS.U16 [2l]), tg2 uchar with two threads per 16-bit value's bytes (STS.U8 [l], [l + 64]): each must give s1's
words (the lane mirrored within its group of 64, *3 + 1) in 4096/4096.
Result (2026-12-04 05:46Z, ec8fc0f, rc 0, guard clean, no crash report): PASS on all three, s1's words in 4096/4096:
tg0 (496d2670) 0.106 ms, tg1 (c1f9e608) 0.098 ms, tg2 (f6f4c1e1) 0.109 ms. Threadgroup arrays need no GLVC of the
driver (word 31 the element stride, word 26 4), and 16- and 8-bit threadgroup stores by neighbouring threads into
one word are exact (STS.U16 / STS.U8, no read-modify-write).

pb30 (`pb-gkey-run.sh --mesh pb30 60`, pb-mesh-run.sh): the reference for native mesh. Metal's mesh functions
(air.set_position_mesh, set_vertex_data_mesh, set_index_mesh, set_primitive_count_mesh) map onto NVIDIA's
llvm.nvvm.write.attribute / write.mesh.index, but the CPU lowering cannot be the reference: its dp is all zero, and
for a whole uvec3 of triangle indices it writes one byte at 4 + primitive (it also emits a vector-to-i8 constant cast
LLVM 18/20 cannot read). P16 (NVG_PB_GFX=6) draws g.vert's triangle from a mesh shader (g.mesh) with g.frag on the
RTX 5050, exports its binaries (the mesh key's slot) and draws again from them; m0 runs under the hook in capture
mode, which saves the ICD's own GLVC of the mesh stage (the real dp template, index and attribute writes).
pb30 result: PASS (m0 and m1, P16 and P12 4096/4096). The mesh binary's key ends in slot 7, the fragment's in 1. The driver
presents a mesh stage to NVVM as ExecutionModelMeshNV (5268), not MeshEXT. Fed the driver's own request words (dp
fields, and the dead-output mask at req+0x130/0x138), the CPU lowering of g.mesh gives the driver's bitcode exactly; it is
the oracle for mesh (air2nvvm.cpp, Lower::mesh): index of Metal's flat index i at write.mesh.index.i8(4 + i)
for every topology, the count at write.mesh.index.i32(0), vertex and primitive outputs at slot 19 + location with the
vertex or primitive as the fourth argument, per-primitive props 7,15; dead outputs (deadOutputMask) add 9,15.

pb31 (`pb-gkey-run.sh --meshinj pb31 60`): air2nvvm's own mesh stage (payload/mesh/make_mesh.sh: Metal's meshTriangle
and the hand-written per-thread mt2, no SPIR-V, dp/cgopts from interpose/dp-templates/model-5268) substituted for g.mesh
under the hook with only the pipeline-state keys of the driver, drawn; then from its exported binaries alone, no hook.

pb31 result: PASS (dmt, emt, dmt2, emt2: 4096/4096; SUBSTITUTE model=5268 compile rc=0 with state(7 keys)). The exported
mesh-1 binaries hold air2nvvm's NVuc (found in the inflated blob), and emt/emt2 drew from them with no hook and no SPIR-V.

pb32 (`pb-gkey-run.sh --sweep pb32 60`, pb-sweep-run.sh, P17 in p17_sweep.c, NVG_PB_GFX=8): the pipeline-state sweep.
35 graphics pipelines (dynamic rendering, created, not drawn) under the hook in capture mode, one piece of state varied
each; tools/state_sweep.py runs/pb32 gives the state keys (fragmentOutputMask, dead outputs, blendOpt*, vertexMode and
any other dp key that moves) per configuration: the rules NVGMetal needs to build a GLVC from a Metal pipeline descriptor.

pb37 (`pb-gkey-run.sh --meshobj pb37 60`, pb-mesh-run.sh --inj3): Metal object functions (NVIDIA's task stage, model
5267) and the payload a mesh function reads, from Apple's AIR (fixtures/metal-src/meshobj.air; meshobj_chk.ll for the
checking variant) through air2nvvm, substituted in pb35's task pipeline under the hook (state keys only), then drawn
from the exported binaries alone. The forms are NVIDIA's (CPU lowerings of GLSL task shaders with the driver's request,
2026-12-04): the payload a [N x i32] addrspace(3) global with class-0 records (word 3 = 0x80) and the placement the ICD
gives payload members (word 26 = 5, word 29 = 0x20: the task header holds 0x00-0x1f); the grid the task header
write.mesh.task.i32 4/8/12/16 writes, zeroed by thread 0 then set by whichever thread calls set_threadgroups_per_grid.
On the CPU the compiled SASS equals the driver's for pb35's task (payload ISBEWR [0x20]/[0x24], header [0x4]-[0x10]),
and the mesh reads ISBERD [0x20] as the driver's once meshUsesTaskShader is true (which the state splice and
nvg_glvc_state give).

pb40 (`pb-gkey-run.sh --nvgl pb40 60`, then `--nvgl2 pb40b 60`; pb-nvgl-run.sh, P19, NVG_PB_NVGL=1|2): NVGMetal's
compute pipeline layout as metal/core/nvg_device.c makes it (set 0 = binding 640 uniform buffer dynamic, the 31-entry
u64 address table at a dynamic offset; 48 B of push constants, the dispatch region; timelineSemaphore, synchronization2,
bufferDeviceAddress, shaderInt64, pipelineBinaries). Without the resolved record words of that layout (CONTRACT §11e)
NVIDIA's compiler drops every table access: on the CPU nvglTable compiles to an empty kernel, and with MetalTest's n9
rules on n9's layout to LDG.E.64 of the table entries, LDG/IMAD/STG (nvg_shader_set_compute_layout = resolve_layout.py
byte for byte). Round 1 is the oracle under the hook (nvgl.comp, nvgls.comp from SPIR-V with LOWERDUMP): the driver's
GLVC and Lower's layout entries, from which `derive_resolved.py --no-lower --c-rules` gives payload/nvgl/rules.txt and
one lower.txt becomes payload/nvgl/layout.txt. Round 2 runs fixtures/metal-src/nvgl.ll's nvglTable and nvglTableShared
through nvg_shader_compute_pipeline with them: every dispatch must be 4096/4096. P19 mode 1 passes on lavapipe
(NVG_PB_ANY_DEVICE=1: 4096/4096 both).
Round 1 passed (both 4096/4096 with and without the hook; 156 rule pairs). Round 2 (pb40b, 31fd8f1) created nvglTable's
pipeline (rc 0, one donation) and its first dispatch faulted: Xid 13, MMU fault on 4 SMs, fence -4, RM recovered and
WindowServer was untouched. The NVuc has the driver's nvgl section layout (kinds 3, 69, 1, 33, 57) and its SASS reads
the table from c[0x2][0x0..0x10] as the driver's does; the state block is nvg_s3_state_compute's, derived from exports
whose shaders used storage buffers only, and nothing in it binds constant bank 2 (the dynamic uniform buffer), so the
kernel's table loads read whatever that bank holds. Round 3 (`pb-gkey-run.sh --nvgl3 pb40c 60`, NVG_PB_NVGL=3: mode 1
with CAPTURE_DATA, nothing of ours on the GPU) exports the driver's nvgl, nvgls and the compute donor in this layout
(e1/<name>-0.{key,bin}); `tools/pb_blob.py split` of each against nvg_s3_state_compute gives the words a uniform buffer
binding sets. No AIR round on this layout until nvg_s3 writes them.
Round 3 (pb40c, 6e1bf72) passed (nvgl, nvgls 4096/4096; donor created, not dispatched) and exported the three. Against
nvg_s3_state_compute, every pipeline of the layout has 0x34 = 0 and 0x50 = 0x100 (the donor too); the two that read the
table add 0x30 = 1, 0x64 = 2, 0x68 = 3 and 0x2dc = 5; nvgls (256 B of threadgroup memory) 0x54 = 0x1000000 and
0x58 = 0x100, as pb8's s1/s2. nvg_s3_state_compute_table writes them (host check: equal to each export with hash and
tail words zeroed, all 187 words), and nvg_shader_compute_pipeline uses it for a kernel of this layout (lr_fp
6fc0f39f6161cb8a; any other layout is refused until its state is measured), the bank words only when the kernel's
buffer_mask is not 0. Round 2 again with that: `pb-gkey-run.sh --nvgl2 pb40d 60`.

pb41 (`pb-gkey-run.sh --oracle pb41 60`, pb-oracle-run.sh, layout_oracle.c): NVGMetal's fixed pipeline layouts
(metal/core/nvg_device.h, eba69bd: per stage one argument set with every band of nvg_binding_abi.h, 289 bindings;
compute {set 0, empty, heap}, graphics {vertex set, fragment set, heap}; the heap set 2 with five update-after-bind
arrays; 48 B of push constants). The probe links NVGMetal's device layer and takes the layouts from
nvg_device_compute_layout / nvg_device_graphics_layout, so nothing is rebuilt. Under the hook in capture mode with
LOWERDUMP it creates the driver's own SPIR-V pipelines (oracle/: table, threadgroup memory, sampled texture and
sampler, storage texture, the five heap arrays; vertex and fragment with table, texture, sampler and heap; a fragment
storage texture when the device has fragmentStoresAndAtomics; the compute and graphics donors) with CAPTURE_DATA and
exports every binary; nothing is dispatched or drawn. From it: rules per model (derive_resolved.py), each layout's
layout.txt and S3 state block, for nvg_shader. Self-test: LAYOUT_ORACLE_ANY_DEVICE=1 on lavapipe creates every pipeline
(no exports there).

pb42 (`pb-gkey-run.sh --oracle-sweep pb42 60`, then `--oracle-derive pb42`): pb41 showed state words that follow a
kernel's resources (0x30, 0x34, 0x64, 0x68, 0x2dc; 0x5c in a fragment stage), one export each. layout_oracle's sweep
mode creates and exports oracle/sweep's variants (gen_sweep.py: push-only and table buffers, 1/2/4 sampled textures
with and without samplers, a high band index, storage textures, each heap binding alone, a mix; fragment stages with
table, buffer device address, texture, storage texture) on NVGMetal's fixed layouts, with no hook and nothing run;
s3_states.py gives each one's words, to fit the rule nvg_s3 needs before nvg_shader takes such kernels.
