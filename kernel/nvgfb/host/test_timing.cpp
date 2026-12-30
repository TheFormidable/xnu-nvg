/* SPDX-License-Identifier: GPL-3.0-only
 * Black box of nvgfb_timing_range (docs/reescritura/nvgfb_timing.md) on a stand-in of IODisplayTimingRangeV1 with the
 * fields it sets (IOKit/graphics/IOGraphicsTypes.h). */
#include <cstdint>
#include <cstdio>
#include <cstring>
typedef uint32_t UInt32; typedef uint64_t UInt64;
struct IODisplayTimingRangeV1 {
    UInt64 minPixelClock, maxPixelClock;
    UInt32 supportedSyncFlags, supportedSignalConfigs, minFrameRate, maxFrameRate, minLineRate, maxLineRate, maxHorizontalTotal, maxVerticalTotal;
    UInt32 charSizeHorizontalActive, charSizeHorizontalBlanking, charSizeHorizontalSyncOffset, charSizeHorizontalSyncPulse;
    UInt32 charSizeVerticalActive, charSizeVerticalBlanking, charSizeVerticalSyncOffset, charSizeVerticalSyncPulse;
    UInt32 charSizeHorizontalBorderLeft, charSizeHorizontalBorderRight, charSizeVerticalBorderTop, charSizeVerticalBorderBottom;
    UInt32 charSizeHorizontalTotal, charSizeVerticalTotal;
    UInt32 minHorizontalActiveClocks, maxHorizontalActiveClocks, maxHorizontalBlankingClocks, maxHorizontalSyncOffsetClocks;
    UInt32 minHorizontalPulseWidthClocks, maxHorizontalPulseWidthClocks, minVerticalActiveClocks, maxVerticalActiveClocks;
    UInt32 maxVerticalBlankingClocks, maxVerticalSyncOffsetClocks, minVerticalPulseWidthClocks, maxVerticalPulseWidthClocks;
    UInt32 maxNumLinks, minLink0PixelClock, maxLink0PixelClock, minLink1PixelClock;
    UInt32 supportedPixelEncoding, supportedBitsPerColorComponent, supportedColorimetryModes, supportedDynamicRangeModes;
};
enum { kIORangeSupportsSeparateSyncs = 1, kIODigitalSignal = 1, kIORangePixelEncodingRGB444 = 1, kIORangeBitsPerColorComponent8 = 2,
       kIORangeColorimetryNativeRGB = 1, kIORangeColorimetrysRGB = 2, kIORangeDynamicRangeSDR = 1 };
#include "../src/nvgfb_timing.inc"

static int fails, checks;
#define CHECK(f, v) do { checks++; if ((UInt64)r.f != (UInt64)(v)) { fails++; std::printf("FAIL %s: " #f " = %llu\n", name, (unsigned long long)r.f); } } while (0)

static void run(const char *name, UInt64 clk, UInt32 hz, UInt64 wantClk, UInt32 wantHz)
{
    IODisplayTimingRangeV1 r;
    std::memset(&r, 0, sizeof r);
    nvgfb_timing_range(r, clk, hz);
    CHECK(minPixelClock, 25000000); CHECK(maxPixelClock, wantClk); CHECK(supportedSyncFlags, 1); CHECK(supportedSignalConfigs, 1);
    CHECK(minFrameRate, 23); CHECK(maxFrameRate, wantHz); CHECK(minLineRate, 10000); CHECK(maxLineRate, 1000000);
    CHECK(maxHorizontalTotal, 16384); CHECK(maxVerticalTotal, 16384);
    const UInt32 *unit = &r.charSizeHorizontalActive;
    for (int i = 0; i < 14; i++) { checks++; if (unit[i] != 1) { fails++; std::printf("FAIL %s: charSize %d\n", name, i); } }
    CHECK(minHorizontalActiveClocks, 320); CHECK(maxHorizontalActiveClocks, 8192);
    CHECK(maxHorizontalBlankingClocks, 8192); CHECK(maxHorizontalSyncOffsetClocks, 8192);
    CHECK(minHorizontalPulseWidthClocks, 1); CHECK(maxHorizontalPulseWidthClocks, 8192);
    CHECK(minVerticalActiveClocks, 200); CHECK(maxVerticalActiveClocks, 8192);
    CHECK(maxVerticalBlankingClocks, 8192); CHECK(maxVerticalSyncOffsetClocks, 8192);
    CHECK(minVerticalPulseWidthClocks, 1); CHECK(maxVerticalPulseWidthClocks, 8192);
    CHECK(maxNumLinks, 1); CHECK(minLink0PixelClock, 25000); CHECK(maxLink0PixelClock, wantClk / 1000); CHECK(minLink1PixelClock, 0);
    CHECK(supportedPixelEncoding, 1); CHECK(supportedBitsPerColorComponent, 2); CHECK(supportedColorimetryModes, 3);
    CHECK(supportedDynamicRangeModes, 1);
}

int main()
{
    run("measured", 1188000000ull, 165, 1188000000ull, 165);
    run("unknown", 0, 0, 600000000ull, 240);
    std::printf("test_timing: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
