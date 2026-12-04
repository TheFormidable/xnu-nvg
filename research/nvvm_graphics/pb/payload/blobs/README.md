Pipeline binaries of inj.comp's pipeline (layout of P7), composed by `tools/pb_blob.py` from pb3's two exports:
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
