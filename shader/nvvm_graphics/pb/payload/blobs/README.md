Pipeline binaries of inj.comp's pipeline (layout of P7), composed by `shader/nvvm_graphics/tools/pb_blob.py` from pb3's two exports:
`f` (the driver's own compile, g*3 + 1) and `d` (air2nvvm's NVuc substituted by the hook, g*3 + 100001). Key: the
20 bytes both exports carry (identical). `pb-blob-run.sh` creates a pipeline from each with no SPIR-V module (P8).

| blob | content | expected if only the NVuc decides |
|---|---|---|
| x1 | d, inflated and compressed again by pb_blob.py | +100000 |
| x2 | magic + d's NVuc + f's state with d's words 0x50..0x6f and 0x2a8..0x2b7 + f's tail (the driver's own GLVC) | +100000 |
| x4 | d with the 8-byte value at state+0x2a8 zeroed (is it checked?) | +100000 |
| x6 | f, inflated and compressed again | +0 |

A blob the driver refuses fails at vkCreatePipelineBinariesKHR or pipeline creation, before any submission.

pb4 (2026-12-04, guard clean): x1, x2 and x4 +100000 and x6 +0, all 4096/4096, pipeline creation 0.13-0.15 ms. The
driver runs the NVuc it is given: our own zstd frame is accepted, the tail (the driver's GLVC of the same shader) does
not override it, and the 8-byte value at state+0x2a8 is not checked.

pb5 (`make_y.py`, same key and layout):

| blob | content | question |
|---|---|---|
| y1 | x1's NVuc and state + the tail of another shader (pb2's pb.comp, its words 0x2d0..0x2e3) | is the tail's content used at all? |
| y2 | x1's NVuc and state, no tail (state words 0x2d0, 0x2d8, 0x2e0 zeroed) | is a blob without GLVC accepted? |
| y3 | x1 with the state's local size x (word 0x38) 32 instead of 64 | does the state drive the launch? |
| y4 | x1 with the driver compile's words 0x50..0x6f (0x100, 2, 7) | what those words change |

All expect g*3 + 100001 if only the NVuc decides. y3 may write fewer words (a smaller workgroup with the same NVuc
stays inside the buffer). y2 may be refused at creation, which is an answer too.

pb5 (2026-12-04, guard clean): y1 +100000 4096/4096 (another shader's tail is not used), y2 +100000 4096/4096 (a blob
with no tail at all is accepted and runs), y4 +100000 4096/4096 (words 0x50..0x6f do not matter), y3 2048/4096 (the
state's local size, word 0x38, drives the launch: 32 threads per group ran half the grid). A compute pipeline binary
is therefore `NVDANVVM` + NVuc + the 748-byte state with our workgroup size, with no GLVC.

pb6 (`make_z.sh`): z1 is built entirely in the cloud from a kernel the Mac never compiled (`inj.ll` with +200000),
compiled on the CPU by NVIDIA's compiler and wrapped by `pb_blob.py build` (x1's state template, local size 64, no
GLVC). The CPU NVuc of pb3's kernel equals the Mac's after normalization, and equals the NVuc inside the driver's
export. Expected: g*3 + 1 + 200000 in 4096/4096 (`pb-blob-run.sh pb6 60 z1:200000`).

pb6 (2026-12-04 03:29Z, guard clean): z1 4096/4096 with g*3 + 1 + 200000, pipeline creation 0.139 ms. A kernel the
Mac never compiled, compiled on the CPU in the cloud and wrapped there, runs on the RTX 5050 through the public
VK_KHR_pipeline_binary API with no SPIR-V module, no hook and no driver export.

pb7 (`make_w.sh`): the blob builder moves to C, `native/inproc/nvg_s3_blob.c`, the code NVGMetal links (host test
`native/tests/test_s3_blob.sh`: its z1 decodes, with zstandard, to pb6's z1.bin byte for byte). Three things a production
path cannot take from a driver export, one per blob, all of z1's kernel (expect g*3 + 1 + 200000):

| blob | content | question |
|---|---|---|
| w1 | the zstd frame in raw (stored) blocks, no compressor; x1's state and key | does the driver's decoder take raw blocks? |
| w2 | w1 with `nvg_s3_state_compute`: the state no export was read for (hash at +0x2a8 zero) | is a state built from nothing enough? |
| w3 | w2 with a key of our own (`nvg_s3_key`: 16 bytes of the shader identity + u32 5) | does the driver take a key it never made? |

`pb-blob-run.sh pb7 60 w1:200000 w2:200000 w3:200000`. A refusal at creation is an answer; w2 and w3 only mean
something if w1 passes.

pb7 (2026-12-04 03:37Z, guard clean): w2 PASS 4096/4096 (+200000, 0.110 ms): a raw-block zstd frame and a state
built from nothing (nvg_s3_state_compute) are accepted. w3 FAIL: the binary is created, but the pipeline returns
VK_PIPELINE_COMPILE_REQUIRED with our own key, so the driver checks the key. w1 crashed the probe (SIGSEGV inside
vkCreatePipelineBinariesKHR's caller path, after "P8 input"): w1 differs from w2 only in the 10 non-zero hash bytes at
state +0x2a8 (x1's), so a non-zero hash with raw blocks crashes where pb6's compressed z1 with the same hash ran.

pb8 (2026-12-04 03:37Z, guard clean): s1-s4 4096/4096 and exported (s1.bin, s2.bin here). State words beyond x1's:
0x38..0x40 the local size (s4: 8, 4, 2); 0x44 the threadgroup bytes (s1 0x100, s2 0x4000); 0x54 = 0x1000000 and
0x58 = 0x100 with threadgroup memory; 0x50 = 0x100 (s3, the subgroup kernel: 0x1000100); 0x64 = 2 and 0x68 = 7 in
every SPIR-V compile (x1, compiled from air2nvvm's GLVC, has 0 there; pb5 y4 showed they do not matter for it).
The NVuc of s1/s2 carry section kind 24 (4 bytes: 0x110 and 0x640, not the threadgroup size).

pb9 (`make_u.sh`; s3_blob_tool pack): u3 is s1's NVuc with the built-in state plus the six words, byte for byte s1's
export state with hash and tail zeroed; u5 the same for s2 with 0x44 = 0x4000; u2 s1 with only 0x44 (are the other
words needed?); v1 w2 with a non-zero hash (is pb7 w1's crash the hash?). w2 with keytest runs P10: the key
vkGetPipelineKeyKHR gives for the create info with no module, and x1's key with one byte flipped at 0, 7, 8, 15, 16
and 19, each a binary and a pipeline created and destroyed, never dispatched: which bytes the driver checks.
`pb-blob-run.sh pb9 60 w2:200000::1 w1:200000 v1:200000 u3:0:s1 u5:0:s2 u2:0:s1` (u2 last: it may fault).

pb9 (2026-12-04 03:48Z, guard clean): w1 PASS 4096/4096 this time, v1 (a non-zero hash of our own) PASS: the hash is
not what crashed pb7's w1. The crash moved: this time the first process (w2 with P10) died the same way, right after
"P8 input" and before P10's first line (stdout is unbuffered), so inside vkGetPipelineKeyKHR, where pb7's w1 died in
vkCreatePipelineBinariesKHR or vkCreateComputePipelines. In both windows the crash was the first probe process. u3 and u5 (state built from nothing, threadgroup 256 B and 16 KiB) and
u2 (only 0x44 = threadgroup bytes, none of 0x50-0x68) PASS 4096/4096: the threadgroup size at 0x44 is the only state
word a threadgroup kernel needs. `nvg_s3_blob_build` now takes it (u2 = `s3_blob_tool build s1.nvuc 64,1,1 u2.bin
tg=256`, host test) and accepts section kind 24.

pb10: the crash and the key. `pb-blob-run.sh pb10 60 w2:200000 w2:200000::1 w2:200000 w3:200000::1` cannot repeat a
name, so p1-p4 are copies: p1 = w2, p2 = w2 with P10, p3 = w2, p4 = w3 (our own key) with P10. If p1 crashes again
and the rest pass, it is the first process of a window; the macOS crash report (~/Library/Logs/DiagnosticReports/
test_pipeline_binary-*.ips) gives the frame.

pb10 (2026-12-04 03:51Z, guard clean): p1 and p3 PASS, p2 and p4 (both with P10) crashed. It is not the first
process: every run with P10 crashed. The macOS crash reports put pb9's and pb10's P10 crashes at
libnvidia-eglcore +0x2ae8d0 (`mov rax, [0x100]; ud2`), which is the driver's trap for a null pointer. P10 asked
vkGetPipelineKeyKHR about a create info with no shader module, which is invalid usage: the fault was the probe's,
not the driver's. P10 now asks for the key of inj.comp's own create info (its SPIR-V module).

pb7's w1 crash is a different one, seen once: eglcore +0xc930a1, a loop that copies 32-byte entries into a 0xb8-byte
stack buffer, with a count that ran past the stack. The same blob passed in pb9 and four times since (w2/p1/p3
are byte-identical except the hash), so the count did not come from the blob. Open: watch for it again.

pb11: `pb-blob-run.sh pb11 60 p2:200000::1 p4:200000::1` (the key test, now valid).

pb12 (`pb-gfx-run.sh pb12 60`): graphics pipeline binaries, the format nvg_s3_blob does not know yet. Process 1: P11
creates g.vert/g.frag's pipeline (fullscreen triangle into a 64x64 R32_UINT target, render pass, empty layout) from
SPIR-V with CAPTURE_DATA, draws, checks (x + 64*y)*3 + 1 in 4096/4096, exports every binary as gfx-<i>.{key,bin}, and
P12 re-creates the pipeline from those files with both stage modules VK_NULL_HANDLE and draws again. Process 2: P12
alone, with no shader module ever created. The exports give the number of binaries per graphics pipeline, the NVuc of
each stage and the graphics state block.

pb11 (2026-12-04 03:56Z, guard clean): p2 PASS. vkGetPipelineKeyKHR on inj.comp's create info gives an 8-byte global
key (f5a327e5bc27b8d0), not a binary key; as a binary key it gives VK_PIPELINE_COMPILE_REQUIRED, and so does x1's
key with any one bit flipped, at byte 0, 7, 8, 15, 16 or 19. p4 (P10 over our own key) crashed at its sixth flip
(byte 19): eglcore +0xd46d3e, in pipeline creation from binaries, which copies each binary's 16 key bytes to
pipeline +0x2d8 + 16 * slot, with slot the key's bytes 16-19 used as an index unchecked (only 0xffffffff is skipped):
0x01000005 wrote 256 MiB past the array. Bytes 16-19 are the stage slot (5 compute; pb12: 0 vertex, 1 fragment); a
key must always carry the exact slot. The same loop then inserts each binary's data into a cache by its 16 bytes
(+0xd46d92); a pipeline that would have to compile returns COMPILE_REQUIRED (pipeline +0x259 bit 0, set when binaries
are given). What the 16 bytes are checked against is still open: a driver key of another shader worked (pb9 u3/u5/u2
ran with s1's and s2's keys in P8's create info).

pb12 (`pb-gfx-run.sh pb12 60`, 2026-12-04 03:56Z, guard clean): PB PASS in both processes. g.vert/g.frag's pipeline
draws 4096/4096 from SPIR-V (117.8 ms), exports 2 binaries, and draws 4096/4096 from them with no shader module (0.21
ms in the same process, 0.63 ms in a fresh one). gfx-0 is the fragment stage (NVuc stage word 2, key slot 1, 8
instructions) and gfx-1 the vertex stage (stage word 1, slot 0); compute NVuc have stage word 5 at +0x10 (the u16 at
+0x12 is 4 in all of them, it is not the stage). Each is the compute container: NVDANVVM, the NVuc and the 748-byte
state, which for both stages is the compute state with 0x34 and 0x38-0x44 zero (`nvg_s3_state_graphics`), plus the
GLVC tail. The render pass, formats and blend come from the create info.

pb13 (`make_h.sh`; two commands): `pb-gfx-run.sh pb13g 60 gfx h` draws from pb12's exports (control) and from h-0/h-1,
their NVuc rebuilt by `nvg_s3_blob_build_graphics` (raw blocks, built-in graphics state, no tail) with the driver's
keys. `pb-blob-run.sh pb13 60 k1:0:s1 k2:200000 w2+x6:200000+0 x6+w2:0+200000`: k1/k2 are binaries with a driver key
of another shader (is the key tied to the data?); w2+x6 and x6+w2 run two binaries that share x1's key one after the
other in one process (does the second run its own NVuc, or what the first left in the driver's cache by that key?).

pb13 (2026-12-04 04:03Z, guard clean): `gfx` and `h` PASS 4096/4096 (0.59 and 0.74 ms): the vertex and fragment
NVuc rebuilt by nvg_s3_blob_build_graphics, with no tail and the built-in graphics state, draw as the driver's exports
do. k1 (u3's s1 NVuc with x1's key) and k2 (w2's z1 NVuc with s1's key) PASS: a key the driver made for another shader
is taken with any content, so the key is not tied to the binary's data. w2+x6 PASS: two binaries with the same key,
one after the other in one process, each ran its own NVuc. x6+w2 crashed creating w2 after x6 (eglcore +0xc930a1, the
crash pb7's w1 had once): a count read during pipeline creation from binaries ran past a stack buffer.

pb14: is that crash the shared key, the order, or chance? `pb-blob-run.sh pb14 60 x6+w2:0+200000 x6+k2:0+200000
z1+w2:200000+200000`: x6+w2 again; x6 then z1's kernel under another driver key (k2 = w2 with s1's key); z1
(compressed, no tail) then w2 (raw, no tail) under one key.

pb14 (2026-12-04 04:14Z, guard clean): x6+w2 crashed again at the same place (reproducible); x6+k2 (another driver
key for the second) and z1+w2 (both tail-less, one key) PASS. The crash needs a driver export with its GLVC tail and
then a tail-less binary under the same key in one process. NVGMetal's binaries are all tail-less; pb15 checks that
two of ours with different kernels can share a key: `pb-blob-run.sh pb15 60 k1+w2:0+200000:s1+inj
w2+k1:200000+0:inj+s1` (k1: s1's NVuc under x1's key; w2: z1's NVuc under x1's key).

pb15 (2026-12-04 04:17Z, guard clean): both crashed on w2, k1+w2 after k1 ran 4096/4096 and w2+k1 with w2 first in
its process (a general-protection fault this time). w2 alone has passed in most windows, so the crash is not about a
shared key or about x6: a tail-less raw-block blob sometimes crashes pipeline creation, more often after another
binary. pb16 (`make_r.py`) measures it: ten processes each of w2 as is (r), z1 compressed without tail (c) and z1's
NVuc in raw blocks with x1's state and GLVC tail (t), interleaved:
`pb-blob-run.sh pb16 60 r0:200000 c0:200000 t0:200000 r1:200000 c1:200000 t1:200000 r2:200000 c2:200000 t2:200000 r3:200000 c3:200000 t3:200000 r4:200000 c4:200000 t4:200000 r5:200000 c5:200000 t5:200000 r6:200000 c6:200000 t6:200000 r7:200000 c7:200000 t7:200000 r8:200000 c8:200000 t8:200000 r9:200000 c9:200000 t9:200000 `

pb16 (2026-12-04 04:20Z, guard clean): 28 of 30 PASS. Both crashes were r (w2 as is: raw blocks, no tail), r2 and r8,
at the same place; c (compressed, no tail) and t (raw blocks with x1's GLVC tail) never crashed. pb17 (`make_q.py`)
asks whether what follows the state block decides it: twenty processes of w2 as is (r10-r29) against twenty of w2
with 4096 zero bytes after the state block (q0-q19, tail words still 0), interleaved:
`pb-blob-run.sh pb17 60 r10:200000 q0:200000 r11:200000 q1:200000 r12:200000 q2:200000 r13:200000 q3:200000 r14:200000 q4:200000 r15:200000 q5:200000 r16:200000 q6:200000 r17:200000 q7:200000 r18:200000 q8:200000 r19:200000 q9:200000 r20:200000 q10:200000 r21:200000 q11:200000 r22:200000 q12:200000 r23:200000 q13:200000 r24:200000 q14:200000 r25:200000 q15:200000 r26:200000 q16:200000 r27:200000 q17:200000 r28:200000 q18:200000 r29:200000 q19:200000 `

pb17 (2026-12-04 04:22Z, guard clean): r 19 of 20 (r26 crashed, the same place), q 20 of 20. Over pb16 and pb17, a
tail-less raw-block blob crashed pipeline creation in 3 of 30 processes, and in 0 of 40 with anything after the
state block (4096 zero bytes, a GLVC tail) or compressed. `nvg_s3_blob` now writes NVG_S3_PAD = 4096 zero bytes after
the state block (host test updated).

pb18 (`make_m.sh`, all built by nvg_s3_blob with the padding): m1 (s1's kernel) and m2 (z1's) under one key, x1's,
in one process, both orders; and hp, pb12's graphics pair rebuilt with the padding:
`pb-blob-run.sh pb18 60 m1+m2:0+200000:s1+inj m2+m1:200000+0:inj+s1` and `pb-gfx-run.sh pb18g 60 hp`.

pb18 (2026-12-04 04:26Z, guard clean, no crash report): m1+m2 and m2+m1 PASS, each kernel 4096/4096 with its own
words: two of our binaries with different kernels share one driver key (x1's) in a process, both orders. pb18g: hp
(the graphics pair rebuilt with the padding) draws 4096/4096 from binaries with no module (0.63 ms). The S3 format
is settled: NVDANVVM | NVuc | state | 4096 zero bytes, raw-block zstd, one driver-made key per stage slot.

pb31 exports (`pb-gkey-run.sh --meshinj`, 2026-12-04 06:02Z, PB PASS): dmt-0/-1 and dmt2-0/-1, the binaries the
driver exported of g.mesh's pipeline with air2nvvm's mt and mt2 substituted by the hook (4096/4096 from the binaries
alone). The mesh stage's NVuc has stage word 9 and its key slot 7; the fragment's, 2 and 1. Both state blocks are
`nvg_s3_state_graphics` but for the hash and tail words, so `nvg_s3_blob_build_graphics` takes the mesh stage
(native/tests/test_s3_blob.sh rebuilds all four). Mesh section kinds: 0x4004b, 45, 53, 54, 55, 58, 83, and 23 in mt2.

pb34 (`make_ms.sh`; `pb-gkey-run.sh --meshs3 pb34 60`): S3 with a mesh stage. ms-1/ms2-1.glvc are air2nvvm --glvc of
mt and mt2, whose CPU-compiled NVuc equals dmt-1/dmt2-1's byte for byte; ms-0/ms2-0 hold g.frag's NVuc. The probe
compiles the mesh GLVC in its own process (nvg_s3_compile) and calls nvg_s3_graphics_pipeline with a mesh stage: the
mesh and fragment keys donated with nvg_s3_keys' mesh donor and the twin of g.frag (gl_FragCoord.xy), cached in
runs/pb34/s3keys.bin; m1 (ms) must draw 4096/4096 twice with one donation, m2 (ms2, a new process) with none.

ctk-0 (pb35 ctask, `pb-gkey-run.sh --meshref`, 2026-12-04 06:43Z, PASS): the task stage's binary of the driver's
g.task + gmt.mesh + g.frag pipeline: NVuc stage word 10, key slot 6, its sections the mesh's with 0x2004c in place of
0x4004b, its state block the graphics one (but hash and tail). The mesh (slot 7) and fragment (slot 1) binaries of the
same pipeline are those of pb31's shape. native/inproc/test_s3_blob.py rebuilds it from its NVuc (s3_blob_tool gfx).

pb38 (`make_tk.sh`; `pb-gkey-run.sh --meshobjs3 pb38 60`): S3 with an object (task) stage from Apple's AIR alone. tk:
objectMain + meshPayload of fixtures/metal-src/meshobj.air; tc: objectChk + meshPayloadChk (meshobj_chk.ll). <n>-0/-1
are the task and mesh stages, air2nvvm --glvc with the state keys NVGMetal computes (metal/core glvc_state_tool,
nvg_glvc_with_state: the object stage as a compute stage, the mesh stage with meshUsesTaskShader true and g.frag's
gl_FragCoord.xy live), and the NVuc NVIDIA's compiler makes of each on the CPU (task: the driver's ISBEWR header and
payload writes; mesh: ISBERD.ATTR.32 [0x20], and [0x24] in tc); <n>-2 is g.frag's NVuc (= ms-0). The probe compiles
<n>-0/-1.glvc in its own process and calls nvg_s3_task_pipeline (keys of slot 6, 7 and 1, kind NVG_S3_KC_TASK).

pb37 and pb38 results (2026-12-04 08:27Z, RTX 5050, 08102c7, guard clean, PASS): pb37 dobj/eobj/dchk/echk 4096/4096 (air2nvvm's
object functions, model 5267, and payload meshes, 5268, under the hook and from their binaries alone). pb38 t1: tk-0/-1
compiled in the probe's process = the cloud's NVuc; nvg_s3_task_pipeline 129.9 ms with one donation, then 0.089 ms, both
4096/4096; t2 (tc, a new process): keys loaded from s3keys.bin (184 bytes), no donation, 0.736 and 0.071 ms, 4096/4096.
Captures: /mnt/project-files/pb37.tgz, pb38.tgz.

pb39 (`pb-gkey-run.sh --shaders3 pb39 60`): no blob at all. NVGMetal's shader compiler (metal/shader/nvg_shader.c) in the
probe's process takes Apple's AIR to the pipeline: libair2nvvm (built on the Mac by air2nvvm/build_macos.sh with
MacPorts' LLVM 20.1.8, the cloud's major), nvg_glvc_with_state, nvg_s3_compile, nvg_s3_*_pipeline. s1 objectChk +
meshPayloadChk + fragPos (meshobj_chk.ll; fragPos is fragPrim reading only the position), s2 meshPrim + fragPrim
(meshobj.air unmodified: primitive id and a per-primitive word linked by name), s3 a3Vert + a3Frag (two varyings),
s4 = s1 in a new process (keys from the file). Each must draw 4096/4096 twice. On the CPU (metal/shader/check_shader.sh)
the same calls give pb38's GLVC and NVuc byte for byte, and the twins are pb25's and pb35's.

pb39 results, on K1 (our NVGRM kernel driver, no reference driver). pb39k (11th boot, 78db00e): s1 and s4 PASS; s2 rc -3
before any donation (the blob builder did not know meshPrim's NVuc section kind 77, which per-primitive mesh outputs
carry, as the driver's own in pb35 cprim; added in 44d61f2), s3 failed in air2nvvm (AIR text without a NUL, a25bd91).
pb39k2 (12th boot, 2026-12-04 20:13Z, bdac47d, guard clean, 0 Xid): PASS on all four, 4096/4096 in both rounds:
s1 133.8 / 13.8 ms, s2 126.5 / 11.1 ms, s3 127.8 / 10.6 ms, s4 23.3 / 15.8 ms (round 0 / round 1: AIR to VkPipeline,
the first with one donation per new interface). s3keys.bin 376 bytes after it.

S3 on K1 (12th boot, 2026-12-04 20:36Z, our NVGRM, air-gate bdac47d; guard clean, 0 Xid in every round): every earlier
S3 round again, PASS. pb27k (--kcache with pb27's s3keys.bin, donated on the normal boot under reference driver): loaded 2,
compute and graphics with 0 donations and 0 refusals, 4096/4096; the persistent cache holds across a reboot and across
the kernel driver (pb27b closed). pb34k (mesh S3: ms-1, ms2-1 = the cloud's NVuc, 1 donation then 0), pb33k (in-process
compiler, a3t = the cloud's NVuc), pb26k (--api), pb36k (clip and primitive id, hook and binaries alone), pb37k (object
functions, hook and binaries alone): all 4096/4096.
