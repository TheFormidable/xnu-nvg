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
