/* Host test of nvgfb_dtrot.h: which rotated detailed timings NVGFramebuffer takes. */
#include <stdio.h>
#include "nvgfb_dtrot.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)

int main(void)
{
    const struct nvgfb_dtrot_raster ras[3] = { { 1920, 1080, 148500000ull }, { 1920, 1080, 210000000ull }, { 1280, 720, 74250000ull } };
    struct nvgfb_dtrot_req r = { 148500000ull, 1920, 1080, 1080, 1920, NVGFB_SCALE_SWAP_AXES | NVGFB_SCALE_INVERT_X, 0, 0, 0 };
    const char *why = 0;
    uint32_t w = 0, h = 0;

    CHECK(nvgfb_dtrot_verdict(&r, ras, 3, 0, 0, &why) == 0 && !why);                 /* 90: turned desktop */
    r.pixel_clock = 210100000ull;
    CHECK(nvgfb_dtrot_verdict(&r, ras, 3, 0, 0, &why) == 1);                          /* within 0.5 % of the second */
    r.pixel_clock = 220000000ull;
    CHECK(nvgfb_dtrot_verdict(&r, ras, 3, 0, 0, &why) < 0 && why);                    /* no such raster */
    r.pixel_clock = 148500000ull;
    r.scaler_flags = NVGFB_SCALE_INVERT_X | NVGFB_SCALE_INVERT_Y; r.h_scaled = 1920; r.v_scaled = 1080;
    CHECK(nvgfb_dtrot_verdict(&r, ras, 3, 0, 0, &why) == 0);                          /* 180 keeps the sides */
    r.h_scaled = 1600; r.v_scaled = 900;
    CHECK(nvgfb_dtrot_verdict(&r, ras, 3, 0, 0, &why) < 0);                           /* scaled: head scaler */
    r.scaler_flags = 0; r.h_scaled = 2880; r.v_scaled = 1620;
    CHECK(nvgfb_dtrot_verdict(&r, ras, 3, 0, 0, &why) < 0);                           /* HiDPI/DSR: refused */
    r.h_scaled = 0; r.v_scaled = 0;
    CHECK(nvgfb_dtrot_verdict(&r, ras, 3, 0, 0, &why) == 0);                          /* plain base timing: accepted */
    r.h_scaled = 1920; r.v_scaled = 1080;
    CHECK(nvgfb_dtrot_verdict(&r, ras, 3, 0, 0, &why) == 0);                          /* desktop = raster: accepted */
    r.scaler_flags = NVGFB_SCALE_SWAP_AXES; r.h_scaled = r.v_scaled = 0;
    CHECK(nvgfb_dtrot_verdict(&r, ras, 3, 0, 0, &why) < 0);                           /* rotation needs the size */
    r.h_scaled = 1080; r.v_scaled = 1920; r.borders = 2;
    CHECK(nvgfb_dtrot_verdict(&r, ras, 3, 0, 0, &why) < 0);
    r.borders = 0; r.scaler_flags = 0x100;
    CHECK(nvgfb_dtrot_verdict(&r, ras, 3, 0, 0, &why) < 0);
    /* HiDPI: 1x to 2x the panel raster, and only on it */
    r.scaler_flags = 0; r.h_scaled = 2560; r.v_scaled = 1440;
    CHECK(nvgfb_dtrot_verdict(&r, ras, 3, 1920, 1080, &why) == 0);
    r.h_scaled = 4096; r.v_scaled = 2304;
    CHECK(nvgfb_dtrot_verdict(&r, ras, 3, 1920, 1080, &why) < 0);                     /* over 2x */
    r.h_scaled = 1600; r.v_scaled = 900;
    CHECK(nvgfb_dtrot_verdict(&r, ras, 3, 1920, 1080, &why) < 0);                     /* upscaling stays refused */
    r.h_scaled = 2560; r.v_scaled = 1440;
    CHECK(nvgfb_dtrot_verdict(&r, ras, 3, 3840, 2160, &why) < 0);                     /* not the panel's raster */
    nvgfb_dtrot_desktop(1920, 1080, NVGFB_SCALE_SWAP_AXES, &w, &h);
    CHECK(w == 1080 && h == 1920);
    nvgfb_dtrot_desktop(1920, 1080, NVGFB_SCALE_INVERT_X | NVGFB_SCALE_INVERT_Y, &w, &h);
    CHECK(w == 1920 && h == 1080);
    /* only the twin of the native mode is left out (reinicio24: 1080p60 and 1080p50 share the pixel clock) */
    const struct nvgfb_dt_totals nat = { 148500000, 1920, 1080, 2200, 1125 };
    r.scaler_flags = 0; r.pixel_clock = 148500000; r.h_active = 1920; r.v_active = 1080; r.h_scaled = 0; r.v_scaled = 0;
    CHECK(nvgfb_dt_twins_native(&r, 2200, 1125, &nat));
    r.h_scaled = 1920; r.v_scaled = 1080;
    CHECK(nvgfb_dt_twins_native(&r, 2200, 1125, &nat));
    CHECK(!nvgfb_dt_twins_native(&r, 2640, 1125, &nat));          /* 50 Hz */
    r.h_scaled = 2560; r.v_scaled = 1440;
    CHECK(!nvgfb_dt_twins_native(&r, 2200, 1125, &nat));
    r.h_scaled = 0; r.v_scaled = 0; r.pixel_clock = 228000000;    /* 99.65 Hz keeps HDR */
    CHECK(!nvgfb_dt_twins_native(&r, 2200, 1125, &nat));
    r.pixel_clock = 148500000; r.scaler_flags = NVGFB_SCALE_SWAP_AXES;
    CHECK(!nvgfb_dt_twins_native(&r, 2200, 1125, &nat));
    /* validateDetailedTiming refuses only the HDR10 copy of the native mode, never the SDR timing */
    r.scaler_flags = 0; r.h_scaled = 0; r.v_scaled = 0; r.pixel_clock = 148500000;
    CHECK(nvgfb_dt_refuse_hdr_twin(1, &r, 2200, 1125, &nat));
    CHECK(!nvgfb_dt_refuse_hdr_twin(0, &r, 2200, 1125, &nat));
    r.pixel_clock = 228000000;
    CHECK(!nvgfb_dt_refuse_hdr_twin(1, &r, 2200, 1125, &nat));
    /* HiDPI on its own only on a dense panel (EDID preferred width and size in mm) */
    CHECK(!nvgfb_hidpi_wanted(1920, 527));    /* 24" 1080p, 93 ppi */
    CHECK(!nvgfb_hidpi_wanted(2560, 597));    /* 27" 1440p, 109 ppi */
    CHECK(!nvgfb_hidpi_wanted(1920, 344));    /* 15.6" 1080p, 142 ppi, under 2560 wide */
    CHECK(nvgfb_hidpi_wanted(3840, 597));     /* 27" 4K */
    CHECK(nvgfb_hidpi_wanted(3840, 710));     /* 32" 4K */
    CHECK(nvgfb_hidpi_wanted(3840, 0));       /* 4K with no size in the EDID */
    CHECK(nvgfb_hidpi_wanted(2560, 345));     /* 15.6" 1440p, 188 ppi */
    CHECK(!nvgfb_hidpi_wanted(2560, 0));
    CHECK(!nvgfb_hidpi_wanted(0, 0));
    printf("test_dtrot: %d/%d\n", checks - fails, checks);
    return fails != 0;
}
