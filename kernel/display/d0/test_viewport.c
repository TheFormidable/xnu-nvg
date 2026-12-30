/* SPDX-License-Identifier: GPL-3.0-only
 * Black box of the scaled-desktop change to NVKMS KAPI (docs/reescritura/display-615.md): builds a KAPI requested
 * configuration, runs NVIDIA's translation to NVKMS parameters and checks what it asks of the layer and the head.
 * Built by test_viewport.sh against a patched copy of nvkms-kapi.c, included here to reach its static functions. */
#include "nvkms-kapi.c"

extern int printf(const char *, ...);
void *nvkms_memset(void *p, NvU8 c, size_t n) { unsigned char *b = p; while (n--) *b++ = c; return p; }
void *nvkms_memcpy(void *d, const void *s, size_t n) { unsigned char *a = d; const unsigned char *b = s; while (n--) *a++ = *b++; return d; }

static struct NvKmsKapiDevice dev;
static struct NvKmsKapiSurface surf;
static struct NvKmsKapiRequestedModeSetConfig req;
static struct NvKmsSetModeParams out;
static int fails, checks;

static void check(const char *what, unsigned gw, unsigned gh, unsigned w, unsigned h)
{
    checks++;
    if (gw != w || gh != h) { printf("FAIL %s: %ux%u, expected %ux%u\n", what, gw, gh, w, h); fails++; }
}

#define HEAD 0
static struct NvKmsKapiLayerRequestedConfig *setup(NvU32 sw, NvU32 sh, NvU32 dw, NvU32 dh, int with_surface)
{
    struct NvKmsKapiLayerRequestedConfig *l;
    nvkms_memset(&req, 0, sizeof req);
    req.headsMask = 1u << HEAD;
    req.headRequestedConfig[HEAD].modeSetConfig.bActive = NV_TRUE;
    req.headRequestedConfig[HEAD].modeSetConfig.numDisplays = 1;
    req.headRequestedConfig[HEAD].modeSetConfig.mode.timings.hVisible = 1920;
    req.headRequestedConfig[HEAD].modeSetConfig.mode.timings.vVisible = 1080;
    req.headRequestedConfig[HEAD].flags.modeChanged = NV_TRUE;
    l = &req.headRequestedConfig[HEAD].layerRequestedConfig[NVKMS_KAPI_LAYER_PRIMARY_IDX];
    l->config.surface = with_surface ? &surf : NULL;
    l->config.srcWidth = sw; l->config.srcHeight = sh;
    l->config.dstWidth = dw; l->config.dstHeight = dh;
    l->flags.surfaceChanged = NV_TRUE;
    return l;
}

static void modeset(const char *name, NvU32 sw, NvU32 sh, NvU32 dw, NvU32 dh, int with_surface,
                    NvU32 lw, NvU32 lh, NvU32 vw, NvU32 vh)
{
    const struct NvKmsFlipCommonParams *flip;
    setup(sw, sh, dw, dh, with_surface);
    if (!NvKmsKapiRequestedModeSetConfigToKms(&dev, &req, &out, NV_FALSE)) { printf("FAIL %s: refused\n", name); fails++; return; }
    flip = &out.request.disp[0].head[HEAD].flip;
    check(name, out.request.disp[0].head[HEAD].viewPortSizeIn.width,
          out.request.disp[0].head[HEAD].viewPortSizeIn.height, vw, vh);
    if (with_surface) {
        check(name, flip->layer[NVKMS_MAIN_LAYER].sizeIn.val.width, flip->layer[NVKMS_MAIN_LAYER].sizeIn.val.height, sw, sh);
        check(name, flip->layer[NVKMS_MAIN_LAYER].sizeOut.val.width, flip->layer[NVKMS_MAIN_LAYER].sizeOut.val.height, lw, lh);
    }
}

/* The flip path (no mode set): only the layer is described. */
static void flip_only(const char *name, NvU32 sw, NvU32 sh, NvU32 dw, NvU32 dh, NvU32 lw, NvU32 lh)
{
    static struct NvKmsFlipCommonParams flip;
    struct NvKmsKapiLayerRequestedConfig *l = setup(sw, sh, dw, dh, 1);
    nvkms_memset(&flip, 0, sizeof flip);
    if (!NvKmsKapiLayerConfigToKms(&dev, l, NVKMS_KAPI_LAYER_PRIMARY_IDX, HEAD, &flip, NV_FALSE, NV_FALSE)) {
        printf("FAIL %s: refused\n", name); fails++; return;
    }
    check(name, flip.layer[NVKMS_MAIN_LAYER].sizeOut.val.width, flip.layer[NVKMS_MAIN_LAYER].sizeOut.val.height, lw, lh);
}

int main(void)
{
    surf.hKmsHandle = 7;
    /*                        source      destination  surf  layer out   head viewport in */
    modeset("1:1",            1920, 1080, 1920, 1080,  1,    1920, 1080, 1920, 1080);
    modeset("larger desktop", 2560, 1440, 1920, 1080,  1,    2560, 1440, 2560, 1440);
    modeset("2x desktop",     3840, 2160, 1920, 1080,  1,    3840, 2160, 3840, 2160);
    modeset("smaller source", 1280,  720, 1920, 1080,  1,    1280,  720, 1280,  720);
    modeset("width differs",  2048, 1080, 1920, 1080,  1,    2048, 1080, 2048, 1080);
    modeset("height differs", 1920, 1200, 1920, 1080,  1,    1920, 1200, 1920, 1200);
    modeset("no surface",     2560, 1440, 1920, 1080,  0,       0,    0, 1920, 1080);
    flip_only("flip 1:1",     1920, 1080, 1920, 1080,        1920, 1080);
    flip_only("flip scaled",  2560, 1440, 1920, 1080,        2560, 1440);
    printf("test_viewport: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
