# NVGVideo (metal/video)

Hardware video decode (H.264, HEVC, AV1, VP9) for macOS over **Vulkan Video of the proprietary driver 620.70.06** (design: `../docs/06-video-audio.md`, option V1, no CUDA). Apache-2.0, written from the H.264/H.265 specifications and the Vulkan Video specification; nothing is copied from the fork.

| file | what |
|---|---|
| `nvg_bits.h` | bit reader (u/ue/se, emulation prevention) with an optional trace callback |
| `nvg_nal.{h,c}` | Annex B and length-prefixed splitting, avcC/hvcC |
| `nvg_h264.{h,c}`, `nvg_hevc.{h,c}` | parameter sets and slice headers straight into Khronos `StdVideoH264*`/`StdVideoH265*` |
| `nvg_av1.{h,c}` | AV1 OBU layer: sequence/frame headers, tile groups, film grain, reference-name map straight into `StdVideoAV1*`/`StdVideoDecodeAV1*` |
| `nvg_vp9.{h,c}` | VP9 uncompressed header, superframe index, show_existing_frame, state across frames into `StdVideoVP9*`/`StdVideoDecodeVP9*` |
| `nvg_fdpb.{h,c}` | slot bookkeeping of the frame codecs (AV1/VP9: output order = decode order, 12 slots) |
| `nvg_ivf.h` | IVF reader (tests) |
| `nvg_dpb.{h,c}` | decoded picture buffer: POC, reference marking, output order |
| `nvg_video.{h,c}` | the backend: `nvg_video_open` (from NGI's `vkGetInstanceProcAddr`), `nvg_video_get_info` (probes every codec), `nvg_vdec_*` |
| `dump_headers.c`, `cmp_trace.py`, `test_dpb*.c`, `test_video.c`, `test_video.sh`, `gen_corpus.sh` | host tests |

Use: `nvg_vdec_create` per stream, `nvg_vdec_set_extradata` (avcC/hvcC) when the stream is length-prefixed, `nvg_vdec_decode` per access unit (returns the frames ready to output, in order), `nvg_vdec_read` into NV12/P010 planes, `nvg_vdec_release`, `nvg_vdec_flush` at the end. `NVG_VIDEO_E_RECONFIG`: the format changed; flush, read and release every frame, then decode the same sample again.

## Host test

`sh metal/video/test_video.sh [CORPUS_DIR]` (needs ffmpeg with libx264/libx265 and, for the AV1/VP9 clips, libaom/libvpx (missing encoders are skipped), and Vulkan headers >= 1.4.317 for AV1/VP9 std structs, v1.4.370 in CI; `NVG_VULKAN_INCLUDE` overrides). It generates the corpus, builds with ASan+UBSan and checks, per clip: parsers against `ffmpeg -bsf:v trace_headers` (names, values and bit counts), output order against ffprobe, and the whole backend against a double of the driver that fails on any spec violation (begin/end scope, slot indexes, start codes at slice offsets, aligned buffer ranges, image layouts, crop of the read-back).

AV1/VP9: the parsers are compared element by element with `ffmpeg -bsf:v trace_headers` (`cmp_ivf.py`); the backend runs against the double with extra checks (reference-name/slot maps, tile offsets, distinct output for film grain, no session parameters for VP9) and a synthetic VP9 stream with superframes and show_existing_frame packets (`synth_vp9.py`).

## What is proven and what is not

- Proven on the host: parsers, DPB, the backend's call sequence and bookkeeping (H.264 High/Baseline/High10/MBAFF/crop/CQM/multi-slice, HEVC Main/Main10/multi-slice+WPP, AV1 Main 8/10-bit with tiles/loop restoration/delta-q/film grain/superres/resize/screen content, VP9 profiles 0/2 with segmentation/tiles/error resilience). 4:4:4, 4:2:2, monochrome and >10-bit are refused with a reason.
- **Not proven**: anything on the RTX. The first run on the K1 needs Isaac's written authorization in the K1 thread. Check there: `nvg_vdec_probe` per codec, then decode each clip and compare `framemd5` with the `.md5` files `gen_corpus.sh` writes.
- Assumptions of AV1/VP9 that only the GPU can confirm (written from the spec, no reference code copied): `FeatureEnabled` as a per-segment bitmask; `LoopRestorationSize` in pixels; `RefFrameSignBias` relative to the current frame; tile offsets point after the `tile_size_bytes` field and sizes exclude it; `frameHeaderOffset=0`; tile offsets need no alignment; VP9 `UsePrevFrameMvs` = same size, last shown, last not intra-only, no error resilience; VP9 interpolation filter literal mapping; film grain needs a distinct output image. If the first clip shows corruption, check these first.
- Not implemented: PAFF/field pictures, FMO/ASO, HEVC multilayer/3D/SCC, AV1 Annex B and large-scale tile, 4:2:2/4:4:4, encode, VideoToolbox registration, zero-copy IOSurface output (waits for NVGA's nv12 plane-1 limit).
