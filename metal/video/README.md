# NVGVideo (metal/video)

Hardware video decode (H.264, HEVC, AV1, VP9) and encode (H.264, HEVC, AV1) for macOS over **Vulkan Video of the proprietary driver 620.70.06** (design: `docs/historico/diseno/06-video-audio.md`, option V1, no CUDA). Apache-2.0, written from the H.264/H.265 specifications and the Vulkan Video specification; nothing is copied from the reference driver.

| file | what |
|---|---|
| `nvg_bits.h` | bit reader (u/ue/se, emulation prevention) with an optional trace callback |
| `nvg_nal.{h,c}` | Annex B and length-prefixed splitting, avcC/hvcC |
| `nvg_h264.{h,c}`, `nvg_hevc.{h,c}` | parameter sets and slice headers straight into Khronos `StdVideoH264*`/`StdVideoH265*` |
| `nvg_av1.{h,c}` | AV1 OBU layer: sequence/frame headers, tile groups, film grain, reference-name map straight into `StdVideoAV1*`/`StdVideoDecodeAV1*` |
| `nvg_vp9.{h,c}` | VP9 uncompressed header, superframe index, show_existing_frame, state across frames into `StdVideoVP9*`/`StdVideoDecodeVP9*` |
| `nvg_fdpb.{h,c}` | slot bookkeeping of the frame codecs (AV1/VP9: output order = decode order, 12 slots) |
| `nvg_ivf.h` | IVF reader (tests) |
| `nvg_video_priv.h` | the loaded entry points and `struct nvg_video`, shared by the decode and encode backends |
| `nvg_venc.c` | encode backend: `nvg_venc_create/encode/headers/destroy` |
| `test_venc.c` | host test of the encode backend against a double of the driver |
| `nvg_dpb.{h,c}` | decoded picture buffer: POC, reference marking, output order |
| `nvg_vt.{h,c}` | the VideoToolbox-shaped layer (samples in, frames into plugin-provided planes, VT status codes); design and the sandbox problem in `VT-INTEGRACION.md`, bundle template in `vtplugin/` |
| `nvg_video.{h,c}` | the backend: `nvg_video_open` (from NGI's `vkGetInstanceProcAddr`), `nvg_video_get_info` (probes every codec), `nvg_vdec_*` |
| `dump_headers.c`, `cmp_trace.py`, `test_dpb*.c`, `test_video.c`, `test_video.sh`, `gen_corpus.sh` | host tests |

Use: `nvg_vdec_create` per stream, `nvg_vdec_set_extradata` (avcC/hvcC) when the stream is length-prefixed, `nvg_vdec_decode` per access unit (returns the frames ready to output, in order), `nvg_vdec_read` into NV12/P010 planes, `nvg_vdec_release`, `nvg_vdec_flush` at the end. `NVG_VIDEO_E_RECONFIG`: the format changed; flush, read and release every frame, then decode the same sample again.

## Host test

`sh metal/video/test_video.sh [CORPUS_DIR]` (needs ffmpeg with libx264/libx265 and, for the AV1/VP9 clips, libaom/libvpx (missing encoders are skipped), and Vulkan headers >= 1.4.317 for AV1/VP9 std structs, v1.4.370 in CI; `NVG_VULKAN_INCLUDE` overrides). It generates the corpus, builds with ASan+UBSan and checks, per clip: parsers against `ffmpeg -bsf:v trace_headers` (names, values and bit counts), output order against ffprobe, and the whole backend against a double of the driver that fails on any spec violation (begin/end scope, slot indexes, start codes at slice offsets, aligned buffer ranges, image layouts, crop of the read-back).

AV1/VP9: the parsers are compared element by element with `ffmpeg -bsf:v trace_headers` (`cmp_ivf.py`); the backend runs against the double with extra checks (reference-name/slot maps, tile offsets, distinct output for film grain, no session parameters for VP9) and a synthetic VP9 stream with superframes and show_existing_frame packets (`synth_vp9.py`).

## Encode (`nvg_venc_*`)

H.264 (High, 8-bit), HEVC (Main/Main10) and AV1 (Main, 8/10-bit) over `VK_KHR_video_encode_*` on the driver's encode queue family (measured: family 4, H264|H265|AV1). IPPP only: an IDR/key frame every `idr_period` frames (or on `force_key`), every other picture predicted from the newest `num_refs` pictures; no B pictures, one slice/tile per picture; constant QP, or CBR/VBR when the driver lists the mode. Input is NV12/P010 planes; the picture is uploaded with a staging buffer and `vkCmdCopyBufferToImage` on the encode queue (the family lists TRANSFER), the visible edge is replicated into the padding and cropped back by the SPS (H.264/HEVC) or the render size (AV1). `nvg_venc_encode` returns one access unit: H.264/HEVC Annex B with the parameter sets from `vkGetEncodedVideoSessionParametersKHR` before each IDR; AV1 with a temporal delimiter and, on key frames, the sequence header OBU before the driver's frame OBU. Sizes must be even and at least 16; H.264 is 8-bit only (NVENC). Nothing is announced beyond what `vkGetPhysicalDeviceVideoCapabilitiesKHR` answers (`nvg_video_info.enc[]`).

`test_venc.c` is a double of the entry points that fails on any spec violation: scope and query order, slot activation, image layouts, aligned bitstream ranges, `RefPicList0`/RPS/`referenceNameSlotIndices` against the reference slots, rate-control chain, the exact bytes copied into the input image. It does **not** produce or decode a real bitstream.

**Not proven on hardware**, to check on the first GPU run (K1 authorization needed): that the driver accepts these Std structures as written (SPS/PPS/VPS/sequence header values, `num_ref_idx_active_override`, HEVC explicit RPS in the slice header with no SPS sets, AV1 `ref_frame_idx` for unused names, `refresh_frame_flags`, tile info for one tile, loop filter/CDEF values, `tile_size_bytes_minus_1`); that `vkCmdResetQueryPool` and the feedback query are accepted on the encode queue; that the parameter-set bytes include start codes; that the AV1 bytes the driver writes are an OBU_FRAME that follows our temporal delimiter. Verify with `ffmpeg -i out.h264|.hevc|.ivf` and `ffprobe`; any mismatch is fixed in `nvg_venc.c`, not hidden.

## What is proven and what is not

- Proven on the host: parsers, DPB, the backend's call sequence and bookkeeping (H.264 High/Baseline/High10/MBAFF/crop/CQM/multi-slice, HEVC Main/Main10/multi-slice+WPP, AV1 Main 8/10-bit with tiles/loop restoration/delta-q/film grain/superres/resize/screen content, VP9 profiles 0/2 with segmentation/tiles/error resilience). 4:4:4, 4:2:2, monochrome and >10-bit are refused with a reason.
- **Not proven**: anything on the RTX. The first run on the K1 needs Isaac's written authorization in the K1 thread. Check there: `nvg_vdec_probe` per codec, then decode each clip and compare `framemd5` with the `.md5` files `gen_corpus.sh` writes.
- Validated on the GPU (K1, RTX 5050, driver 620.70.06, 12-dic): `gpu/nvgvideo_gpu` decodes the 24 clips of `gpu/corpus` (H.264 incl. MBAFF, HEVC 8/10-bit, VP9 profiles 0/2, AV1 8/10-bit incl. tiles, loop restoration, superres, resize, global motion, film grain) bit-identical to FFmpeg's framemd5. What the driver needs and the spec text did not make obvious: H.264 references of frames with `top_field_flag`/`bottom_field_flag` 0; P slices whose references straddle a `frame_num` wrap sent with list 0 spelled out (the decoder orders the initial list by FrameNum); AV1 `LoopRestorationSize` = log2(size) - 5; CDEF secondary strengths as coded (3, not 4); `RefFrameSignBias` as a bitmask per reference; film grain to a separate output picture although the driver reports only DPB/output coincide. Not decoded by the hardware: H.264 10-bit. Not implemented: H.264 PAFF (field pictures).
- Not implemented: PAFF/field pictures, FMO/ASO, HEVC multilayer/3D/SCC, AV1 Annex B and large-scale tile, 4:2:2/4:4:4, B pictures, multiple slices/tiles, temporal/spatial layers and intra refresh in encode, VideoToolbox plugin (the host-tested layer `nvg_vt` exists; the BNDL needs a second SPI census and a sandbox probe on the Mac), zero-copy IOSurface output (waits for NVGA's nv12 plane-1 limit).
