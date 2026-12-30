/* Fixed values of the published timing range, SDR (docs/reescritura/nvgfb_timing.md).
 * Derived from nullmoth/nvidia-macos-driver kexts/NVRMFB/fb/nvrm-fb.cpp; moved here unchanged to be rewritten whole.
 * Copyright (C) 2026 NullMoth Systems and contributors. SPDX-License-Identifier: GPL-3.0-only */
static void nvgfb_timing_range(IODisplayTimingRangeV1 &r, UInt64 maxClk, UInt32 maxHz)
{
    r.minPixelClock = 25000000ull; r.maxPixelClock = maxClk ? maxClk : 600000000ull;
    r.supportedSyncFlags = kIORangeSupportsSeparateSyncs; r.supportedSignalConfigs = kIODigitalSignal;
    r.minFrameRate = 23; r.maxFrameRate = maxHz ? maxHz : 240; r.minLineRate = 10000; r.maxLineRate = 1000000;
    r.maxHorizontalTotal = r.maxVerticalTotal = 16384;
    r.charSizeHorizontalActive = r.charSizeHorizontalBlanking = r.charSizeHorizontalSyncOffset = r.charSizeHorizontalSyncPulse = 1;
    r.charSizeVerticalActive = r.charSizeVerticalBlanking = r.charSizeVerticalSyncOffset = r.charSizeVerticalSyncPulse = 1;
    r.charSizeHorizontalBorderLeft = r.charSizeHorizontalBorderRight = r.charSizeVerticalBorderTop = r.charSizeVerticalBorderBottom = 1;
    r.charSizeHorizontalTotal = r.charSizeVerticalTotal = 1;
    r.minHorizontalActiveClocks = 320; r.maxHorizontalActiveClocks = 8192;
    r.maxHorizontalBlankingClocks = r.maxHorizontalSyncOffsetClocks = 8192;
    r.minHorizontalPulseWidthClocks = 1; r.maxHorizontalPulseWidthClocks = 8192;
    r.minVerticalActiveClocks = 200; r.maxVerticalActiveClocks = 8192;
    r.maxVerticalBlankingClocks = r.maxVerticalSyncOffsetClocks = 8192;
    r.minVerticalPulseWidthClocks = 1; r.maxVerticalPulseWidthClocks = 8192;
    r.maxNumLinks = 1; r.minLink0PixelClock = 25000; r.maxLink0PixelClock = (UInt32)(r.maxPixelClock / 1000);
    r.supportedPixelEncoding = kIORangePixelEncodingRGB444; r.supportedBitsPerColorComponent = kIORangeBitsPerColorComponent8;
    r.supportedColorimetryModes = kIORangeColorimetryNativeRGB | kIORangeColorimetrysRGB;
    r.supportedDynamicRangeModes = kIORangeDynamicRangeSDR;
}
