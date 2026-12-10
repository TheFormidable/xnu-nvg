# NVGVideo (metal/video)

Hardware video decode for macOS over **Vulkan Video of the proprietary driver 620.70.06** (design: `../docs/06-video-audio.md`, option V1, no CUDA). Apache-2.0, written from the H.264/H.265 specifications and the Vulkan Video specification; nothing is copied from the fork.

| file | what |
|---|---|
| `nvg_bits.h` | bit reader (u/ue/se, emulation prevention) with an optional trace callback |
| `nvg_nal.{h,c}` | Annex B and length-prefixed splitting, avcC/hvcC |
| `nvg_h264.{h,c}`, `nvg_hevc.{h,c}` | parameter sets and slice headers straight into Khronos `StdVideoH264*`/`StdVideoH265*` |
| `nvg_dpb.{h,c}` | decoded picture buffer: POC, reference marking, output order |
| `nvg_vt.{h,c}` | the VideoToolbox-shaped layer (samples in, frames into plugin-provided planes, VT status codes); design and the sandbox problem in `VT-INTEGRACION.md`, bundle template in `vtplugin/` |
| `nvg_video.{h,c}` | the backend: `nvg_video_open` (from NGI's `vkGetInstanceProcAddr`), `nvg_video_get_info` (probes every codec), `nvg_vdec_*` |
| `dump_headers.c`, `cmp_trace.py`, `test_dpb*.c`, `test_video.c`, `test_video.sh`, `gen_corpus.sh` | host tests |

Use: `nvg_vdec_create` per stream, `nvg_vdec_set_extradata` (avcC/hvcC) when the stream is length-prefixed, `nvg_vdec_decode` per access unit (returns the frames ready to output, in order), `nvg_vdec_read` into NV12/P010 planes, `nvg_vdec_release`, `nvg_vdec_flush` at the end. `NVG_VIDEO_E_RECONFIG`: the format changed; flush, read and release every frame, then decode the same sample again.

## Host test

`sh metal/video/test_video.sh [CORPUS_DIR]` (needs ffmpeg with libx264/libx265 and the Vulkan headers; `NVG_VULKAN_INCLUDE` overrides). It generates the corpus, builds with ASan+UBSan and checks, per clip: parsers against `ffmpeg -bsf:v trace_headers` (names, values and bit counts), output order against ffprobe, and the whole backend against a double of the driver that fails on any spec violation (begin/end scope, slot indexes, start codes at slice offsets, aligned buffer ranges, image layouts, crop of the read-back).

## What is proven and what is not

- Proven on the host: parsers, DPB, the backend's call sequence and bookkeeping (H.264 High/Baseline/High10/MBAFF/crop/CQM/multi-slice, HEVC Main/Main10/multi-slice+WPP).
- **Not proven**: anything on the RTX. The first run on the K1 needs Isaac's written authorization in the K1 thread. Check there: `nvg_vdec_probe` per codec, then decode each clip and compare `framemd5` with the `.md5` files `gen_corpus.sh` writes.
- Not implemented: PAFF/field pictures, FMO/ASO, HEVC multilayer/3D/SCC (refused with a reason), AV1/VP9 decode, all encode, VideoToolbox plugin (the host-tested layer `nvg_vt` exists; the BNDL needs a second SPI census and a sandbox probe on the Mac), zero-copy IOSurface output (waits for NVGA's nv12 plane-1 limit).
