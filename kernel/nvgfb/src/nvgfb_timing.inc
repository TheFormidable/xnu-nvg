/*
 * Rango de timings SDR que publica el framebuffer (docs/reescritura/nvgfb_timing.md). `r` llega a cero.
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 TheFormidable
 */
static void nvgfb_timing_range(IODisplayTimingRangeV1 &r, UInt64 maxClk, UInt32 maxHz)
{
    const UInt32 largest = 8192;

    r.minPixelClock = 25000000;
    r.maxPixelClock = maxClk ? maxClk : 600000000;
    r.supportedSyncFlags = kIORangeSupportsSeparateSyncs;
    r.supportedSignalConfigs = kIODigitalSignal;
    r.minFrameRate = 23;
    r.maxFrameRate = maxHz ? maxHz : 240;
    r.minLineRate = 10000;
    r.maxLineRate = 1000000;
    r.maxHorizontalTotal = r.maxVerticalTotal = 2 * largest;

    /* granularidad de un píxel en todo */
    r.charSizeHorizontalActive = r.charSizeHorizontalBlanking = 1;
    r.charSizeHorizontalSyncOffset = r.charSizeHorizontalSyncPulse = 1;
    r.charSizeVerticalActive = r.charSizeVerticalBlanking = 1;
    r.charSizeVerticalSyncOffset = r.charSizeVerticalSyncPulse = 1;
    r.charSizeHorizontalBorderLeft = r.charSizeHorizontalBorderRight = 1;
    r.charSizeVerticalBorderTop = r.charSizeVerticalBorderBottom = 1;
    r.charSizeHorizontalTotal = r.charSizeVerticalTotal = 1;

    r.minHorizontalActiveClocks = 320;
    r.minVerticalActiveClocks = 200;
    r.maxHorizontalActiveClocks = r.maxVerticalActiveClocks = largest;
    r.maxHorizontalBlankingClocks = r.maxVerticalBlankingClocks = largest;
    r.maxHorizontalSyncOffsetClocks = r.maxVerticalSyncOffsetClocks = largest;
    r.minHorizontalPulseWidthClocks = r.minVerticalPulseWidthClocks = 1;
    r.maxHorizontalPulseWidthClocks = r.maxVerticalPulseWidthClocks = largest;

    r.maxNumLinks = 1;
    r.minLink0PixelClock = 25000;   /* kHz */
    r.maxLink0PixelClock = (UInt32)(r.maxPixelClock / 1000);

    r.supportedPixelEncoding = kIORangePixelEncodingRGB444;
    r.supportedBitsPerColorComponent = kIORangeBitsPerColorComponent8;
    r.supportedColorimetryModes = kIORangeColorimetryNativeRGB | kIORangeColorimetrysRGB;
    r.supportedDynamicRangeModes = kIORangeDynamicRangeSDR;
}
