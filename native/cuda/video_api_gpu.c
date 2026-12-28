// SPDX-License-Identifier: GPL-3.0-only
/* NVENC and NVDEC through libnvidia-encode.dylib and libnvcuvid.dylib (NVIDIA's own libraries): encode synthetic NV12
 * frames, decode that stream with NVIDIA's parser and decoder, compare the luma on the CPU. Optical Flow: two frames of
 * a textured image moved by (8,4) pixels through libnvidia-opticalflow.dylib; the hardware's vectors must say (8,4).
 * Headers: nv-codec-headers (MIT), fetched by tools/video_api_gpu.sh, and NVIDIA's two Optical Flow headers (BSD-3-Clause,
 * third_party/nvof). */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ffnvcodec/dynlink_cuda.h>
#include <ffnvcodec/dynlink_nvcuvid.h>
#include <ffnvcodec/nvEncodeAPI.h>
typedef struct NV_OF_ROI_RECT NV_OF_ROI_RECT;   /* NVIDIA's header uses the tag as a type (C++) */
#include "nvOpticalFlowCuda.h"

extern tcuInit cuInit;
extern tcuDeviceGet cuDeviceGet;
extern tcuCtxCreate_v2 cuCtxCreate_v2;
extern tcuCtxDestroy_v2 cuCtxDestroy_v2;
extern tcuMemcpy2D_v2 cuMemcpy2D_v2;
extern tcuvidCreateVideoParser cuvidCreateVideoParser;
extern tcuvidParseVideoData cuvidParseVideoData;
extern tcuvidDestroyVideoParser cuvidDestroyVideoParser;
extern tcuvidCreateDecoder cuvidCreateDecoder;
extern tcuvidDecodePicture cuvidDecodePicture;
extern tcuvidMapVideoFrame64 cuvidMapVideoFrame64;
extern tcuvidUnmapVideoFrame64 cuvidUnmapVideoFrame64;
extern tcuvidDestroyDecoder cuvidDestroyDecoder;

#define W 640
#define H 360
#define FRAMES 30
static unsigned luma(int f, int x, int y) { return 16u + (unsigned)((x + 2 * y + 7 * f) % 220); }

struct dec { CUvideodecoder d; unsigned shown; double worst; uint8_t y[W * H]; int err; };
static int on_sequence(void *u, CUVIDEOFORMAT *f)
{
    struct dec *s = u; CUVIDDECODECREATEINFO ci; memset(&ci, 0, sizeof ci);
    const unsigned n = f->min_num_decode_surfaces + 2u;
    if (s->d) return (int)n;
    ci.CodecType = f->codec; ci.ChromaFormat = f->chroma_format; ci.OutputFormat = cudaVideoSurfaceFormat_NV12;
    ci.bitDepthMinus8 = f->bit_depth_luma_minus8; ci.DeinterlaceMode = cudaVideoDeinterlaceMode_Weave;
    ci.ulWidth = f->coded_width; ci.ulHeight = f->coded_height; ci.ulTargetWidth = W; ci.ulTargetHeight = H;
    ci.display_area.right = W; ci.display_area.bottom = H;
    ci.ulNumDecodeSurfaces = n; ci.ulNumOutputSurfaces = 2; ci.ulCreationFlags = cudaVideoCreate_PreferCUVID;
    if ((s->err = (int)cuvidCreateDecoder(&s->d, &ci))) return 0;
    return (int)n;
}
static int on_decode(void *u, CUVIDPICPARAMS *p) { struct dec *s = u; s->err |= (int)cuvidDecodePicture(s->d, p); return !s->err; }
static int on_display(void *u, CUVIDPARSERDISPINFO *i)
{
    struct dec *s = u; if (!i) return 1;
    CUVIDPROCPARAMS vp; memset(&vp, 0, sizeof vp); vp.progressive_frame = 1;
    unsigned long long dp = 0; unsigned pitch = 0;
    if ((s->err = (int)cuvidMapVideoFrame64(s->d, i->picture_index, &dp, &pitch, &vp))) return 0;
    CUDA_MEMCPY2D m; memset(&m, 0, sizeof m);
    m.srcMemoryType = CU_MEMORYTYPE_DEVICE; m.srcDevice = (CUdeviceptr)dp; m.srcPitch = pitch;
    m.dstMemoryType = CU_MEMORYTYPE_HOST; m.dstHost = s->y; m.dstPitch = W; m.WidthInBytes = W; m.Height = H;
    s->err = (int)cuMemcpy2D_v2(&m);
    cuvidUnmapVideoFrame64(s->d, dp);
    if (s->err) return 0;
    double se = 0;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) { const double e = (double)s->y[y * W + x] - luma((int)s->shown, x, y); se += e * e; }
    const double psnr = se > 0 ? 10.0 * log10(255.0 * 255.0 * W * H / se) : 99.0;
    if (psnr < s->worst) s->worst = psnr;
    s->shown++;
    return 1;
}

#define NV(x) do { NVENCSTATUS e_ = (x); if (e_ != NV_ENC_SUCCESS) { printf("VIDEO_API FAIL %s: %s = %d\n", name, #x, (int)e_); goto out; } } while (0)
static int run(const char *name, GUID codec, cudaVideoCodec cv, CUcontext ctx, NV_ENCODE_API_FUNCTION_LIST *a)
{
    int ok = 0; void *enc = NULL; uint8_t *stream = NULL; size_t len = 0, cap = 4u << 20;
    NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS o = { .version = NV_ENC_OPEN_ENCODE_SESSION_EX_PARAMS_VER,
        .deviceType = NV_ENC_DEVICE_TYPE_CUDA, .device = ctx, .apiVersion = NVENCAPI_VERSION };
    NV(a->nvEncOpenEncodeSessionEx(&o, &enc));
    NV_ENC_PRESET_CONFIG pc = { .version = NV_ENC_PRESET_CONFIG_VER, .presetCfg = { .version = NV_ENC_CONFIG_VER } };
    NV(a->nvEncGetEncodePresetConfigEx(enc, codec, NV_ENC_PRESET_P4_GUID, NV_ENC_TUNING_INFO_ULTRA_LOW_LATENCY, &pc));
    NV_ENC_INITIALIZE_PARAMS ip = { .version = NV_ENC_INITIALIZE_PARAMS_VER, .encodeGUID = codec, .presetGUID = NV_ENC_PRESET_P4_GUID,
        .encodeWidth = W, .encodeHeight = H, .darWidth = W, .darHeight = H, .frameRateNum = 30, .frameRateDen = 1,
        .enablePTD = 1, .encodeConfig = &pc.presetCfg, .tuningInfo = NV_ENC_TUNING_INFO_ULTRA_LOW_LATENCY };
    NV(a->nvEncInitializeEncoder(enc, &ip));
    NV_ENC_CREATE_INPUT_BUFFER ib = { .version = NV_ENC_CREATE_INPUT_BUFFER_VER, .width = W, .height = H, .bufferFmt = NV_ENC_BUFFER_FORMAT_NV12 };
    NV_ENC_CREATE_BITSTREAM_BUFFER bb = { .version = NV_ENC_CREATE_BITSTREAM_BUFFER_VER };
    NV(a->nvEncCreateInputBuffer(enc, &ib));
    NV(a->nvEncCreateBitstreamBuffer(enc, &bb));
    if (!(stream = malloc(cap))) goto out;
    for (int f = 0; f < FRAMES; f++) {
        NV_ENC_LOCK_INPUT_BUFFER li = { .version = NV_ENC_LOCK_INPUT_BUFFER_VER, .inputBuffer = ib.inputBuffer };
        NV(a->nvEncLockInputBuffer(enc, &li));
        uint8_t *p = li.bufferDataPtr;
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) p[(size_t)y * li.pitch + x] = (uint8_t)luma(f, x, y);
        memset(p + (size_t)li.pitch * H, 128, (size_t)li.pitch * H / 2);
        NV(a->nvEncUnlockInputBuffer(enc, ib.inputBuffer));
        NV_ENC_PIC_PARAMS pp = { .version = NV_ENC_PIC_PARAMS_VER, .inputBuffer = ib.inputBuffer, .outputBitstream = bb.bitstreamBuffer,
            .bufferFmt = NV_ENC_BUFFER_FORMAT_NV12, .inputWidth = W, .inputHeight = H, .inputPitch = li.pitch,
            .pictureStruct = NV_ENC_PIC_STRUCT_FRAME, .inputTimeStamp = (uint64_t)f };
        NV(a->nvEncEncodePicture(enc, &pp));
        NV_ENC_LOCK_BITSTREAM lb = { .version = NV_ENC_LOCK_BITSTREAM_VER, .outputBitstream = bb.bitstreamBuffer };
        NV(a->nvEncLockBitstream(enc, &lb));
        const int fits = len + lb.bitstreamSizeInBytes <= cap;
        if (fits) { memcpy(stream + len, lb.bitstreamBufferPtr, lb.bitstreamSizeInBytes); len += lb.bitstreamSizeInBytes; }
        NV(a->nvEncUnlockBitstream(enc, bb.bitstreamBuffer));
        if (!fits) goto out;
    }
    a->nvEncDestroyInputBuffer(enc, ib.inputBuffer); a->nvEncDestroyBitstreamBuffer(enc, bb.bitstreamBuffer);
    {
        static struct dec s; memset(&s, 0, sizeof s); s.worst = 99.0;
        CUvideoparser parser = NULL;
        CUVIDPARSERPARAMS par; memset(&par, 0, sizeof par);
        par.CodecType = cv; par.ulMaxNumDecodeSurfaces = 1; par.pUserData = &s;
        par.pfnSequenceCallback = on_sequence; par.pfnDecodePicture = on_decode; par.pfnDisplayPicture = on_display;
        CUresult r = cuvidCreateVideoParser(&parser, &par);
        CUVIDSOURCEDATAPACKET pk; memset(&pk, 0, sizeof pk);
        pk.payload = stream; pk.payload_size = (unsigned long)len; pk.flags = CUVID_PKT_ENDOFSTREAM;
        if (!r) r = cuvidParseVideoData(parser, &pk);
        ok = !r && !s.err && s.shown == FRAMES && s.worst > 30.0;
        printf("VIDEO_API %s %s encode %d frames %zu bytes, decode %u/%d, luma PSNR min %.1f dB (cuvid %d/%d)\n",
               ok ? "PASS" : "FAIL", name, FRAMES, len, s.shown, FRAMES, s.worst, (int)r, s.err);
        if (parser) cuvidDestroyVideoParser(parser);
        if (s.d) cuvidDestroyDecoder(s.d);
    }
out:
    free(stream);
    if (enc) a->nvEncDestroyEncoder(enc);
    return ok;
}

/* Optical Flow: a random 8x8-block texture and the same moved by (MX,MY); flow goes from the input frame to the
 * reference frame, in 1/32 pixel, one vector per 4x4 block. The border (32 px) has no match and is not counted. */
#define MX 8
#define MY 4
#define OW (W / 4)
#define OH (H / 4)
static uint8_t texture(int x, int y)
{
    uint32_t h = (uint32_t)((x + 64) / 8) * 374761393u + (uint32_t)((y + 64) / 8) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (uint8_t)(h >> 24);
}
#define OF(x) do { NV_OF_STATUS e_ = (x); if (e_ != NV_OF_SUCCESS) { printf("VIDEO_API FAIL Optical Flow: %s = %d\n", #x, (int)e_); goto out; } } while (0)
static int copy2d(CUdeviceptr dev, size_t dev_pitch, void *host, size_t width, size_t height, int to_device)
{
    CUDA_MEMCPY2D m; memset(&m, 0, sizeof m);
    if (to_device) { m.srcMemoryType = CU_MEMORYTYPE_HOST; m.srcHost = host; m.srcPitch = width;
                     m.dstMemoryType = CU_MEMORYTYPE_DEVICE; m.dstDevice = dev; m.dstPitch = dev_pitch; }
    else { m.srcMemoryType = CU_MEMORYTYPE_DEVICE; m.srcDevice = dev; m.srcPitch = dev_pitch;
           m.dstMemoryType = CU_MEMORYTYPE_HOST; m.dstHost = host; m.dstPitch = width; }
    m.WidthInBytes = width; m.Height = height;
    return (int)cuMemcpy2D_v2(&m);
}
static int optical_flow(CUcontext ctx)
{
    int ok = 0; uint32_t api = 0;
    if (NvOFGetMaxSupportedApiVersion(&api)) { printf("VIDEO_API FAIL Optical Flow version\n"); return 0; }
    NV_OF_CUDA_API_FUNCTION_LIST a; memset(&a, 0, sizeof a);
    NvOFHandle of = NULL; NvOFGPUBufferHandle buf[3] = { 0 };   /* input, reference, output */
    static uint8_t img[W * H]; static NV_OF_FLOW_VECTOR flow[OW * OH];
    CUdeviceptr ptr[3]; size_t pitch[3];
    OF(NvOFAPICreateInstanceCuda(NV_OF_API_VERSION, &a));
    OF(a.nvCreateOpticalFlowCuda(ctx, &of));
    NV_OF_INIT_PARAMS ip; memset(&ip, 0, sizeof ip);
    ip.width = W; ip.height = H; ip.outGridSize = NV_OF_OUTPUT_VECTOR_GRID_SIZE_4;
    ip.mode = NV_OF_MODE_OPTICALFLOW; ip.perfLevel = NV_OF_PERF_LEVEL_MEDIUM;
    OF(a.nvOFInit(of, &ip));
    for (int i = 0; i < 3; i++) {
        const NV_OF_BUFFER_DESCRIPTOR d = { .width = i < 2 ? W : OW, .height = i < 2 ? H : OH,
            .bufferUsage = i < 2 ? NV_OF_BUFFER_USAGE_INPUT : NV_OF_BUFFER_USAGE_OUTPUT,
            .bufferFormat = i < 2 ? NV_OF_BUFFER_FORMAT_GRAYSCALE8 : NV_OF_BUFFER_FORMAT_SHORT2 };
        OF(a.nvOFCreateGPUBufferCuda(of, &d, NV_OF_CUDA_BUFFER_TYPE_CUDEVICEPTR, &buf[i]));
        NV_OF_CUDA_BUFFER_STRIDE_INFO si; memset(&si, 0, sizeof si);
        OF(a.nvOFGPUBufferGetStrideInfo(buf[i], &si));
        ptr[i] = a.nvOFGPUBufferGetCUdeviceptr(buf[i]); pitch[i] = si.strideInfo[0].strideXInBytes;
    }
    for (int i = 0; i < 2; i++) {
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) img[y * W + x] = texture(x - i * MX, y - i * MY);
        if (copy2d(ptr[i], pitch[i], img, W, H, 1)) goto out;
    }
    const NV_OF_EXECUTE_INPUT_PARAMS in = { .inputFrame = buf[0], .referenceFrame = buf[1], .disableTemporalHints = 1 };
    NV_OF_EXECUTE_OUTPUT_PARAMS op = { .outputBuffer = buf[2] };
    OF(a.nvOFExecute(of, &in, &op));
    if (copy2d(ptr[2], pitch[2], flow, OW * sizeof *flow, OH, 0)) goto out;
    unsigned good = 0, total = 0; double sx = 0, sy = 0;
    for (int y = 8; y < OH - 8; y++)
        for (int x = 8; x < OW - 8; x++) {
            const double fx = flow[y * OW + x].flowx / 32.0, fy = flow[y * OW + x].flowy / 32.0;
            sx += fx; sy += fy; total++; good += fabs(fx - MX) <= 0.5 && fabs(fy - MY) <= 0.5;
        }
    ok = good * 100u >= total * 95u;
    printf("VIDEO_API %s Optical Flow api %u.%u: %u/%u vectores = (%d,%d), media (%.2f,%.2f)\n",
           ok ? "PASS" : "FAIL", api >> 4, api & 15, good, total, MX, MY, sx / total, sy / total);
out:
    for (int i = 0; i < 3; i++) if (buf[i]) a.nvOFDestroyGPUBufferCuda(buf[i]);
    if (of) a.nvOFDestroy(of);
    return ok;
}

int main(void)
{
    uint32_t api = 0; CUdevice dev; CUcontext ctx; CUresult r;
    if ((r = cuInit(0)) || (r = cuDeviceGet(&dev, 0)) || (r = cuCtxCreate_v2(&ctx, 0, dev))) { printf("VIDEO_API FAIL CUDA %d\n", (int)r); return 1; }
    NV_ENCODE_API_FUNCTION_LIST a = { .version = NV_ENCODE_API_FUNCTION_LIST_VER };
    if (NvEncodeAPIGetMaxSupportedVersion(&api) || NvEncodeAPICreateInstance(&a)) { printf("VIDEO_API FAIL NvEncodeAPI\n"); return 1; }
    printf("VIDEO_API NVENC api %u.%u\n", api >> 4, api & 15);
    int ok = run("H.264", NV_ENC_CODEC_H264_GUID, cudaVideoCodec_H264, ctx, &a);
    ok &= run("HEVC", NV_ENC_CODEC_HEVC_GUID, cudaVideoCodec_HEVC, ctx, &a);
    const int flow_ok = optical_flow(ctx);
    cuCtxDestroy_v2(ctx);
    return !(ok && flow_ok);
}
