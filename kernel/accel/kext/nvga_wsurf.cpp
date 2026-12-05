// SPDX-License-Identifier: Apache-2.0
// NVGAccelerator, A6: the slots of the legacy surface (NVGASurface, IOAccelLegacySurface) and of the 2D context
// (NVGA2DContext, IOAccel2DContext2) that WindowServer opens (NVGA-0 §2.6: 7 surfaces and one 2D context under the
// fork's NVAccel). Moved here unchanged from NVGAccelerator.cpp; their metaclasses and counted externalMethod stay there.
// Compiles on the cloud's host stubs as well as with the Mac SDK.
#include "NVGAccelerator.h"

nvga_ret_t NVGASurface::copyFromBuffer(int, int, int, int, unsigned int, unsigned int, IOAccelEvent*, IOAccelResource2*, IOAccelSysMemory*, unsigned int, unsigned long long, unsigned int)   // slot 300
{
    NVGA_NOT_YET("NVGASurface::copyFromBuffer");
    return 0;
}

nvga_ret_t NVGASurface::copyToBuffer(int, int, int, int, unsigned int, unsigned int, IOAccelEvent*, IOAccelResource2*, IOAccelSysMemory*, unsigned int, unsigned long long, unsigned int)   // slot 301
{
    NVGA_NOT_YET("NVGASurface::copyToBuffer");
    return 0;
}

nvga_ret_t NVGASurface::submitSwapCopy(IOAccelEvent*, IOAccelResource2*, IOAccelResource2*)   // slot 302
{
    NVGA_NOT_YET("NVGASurface::submitSwapCopy");
    return 0;
}

nvga_ret_t NVGASurface::shapeSurface(unsigned int, unsigned short, unsigned short)   // slot 306
{
    NVGA_NOT_YET("NVGASurface::shapeSurface");
    return 0;
}

nvga_ret_t NVGASurface::getDirtyBufferBitsFromPrivateModeBits(unsigned long long)   // slot 307
{
    NVGA_NOT_YET("NVGASurface::getDirtyBufferBitsFromPrivateModeBits");
    return 0;
}

nvga_ret_t NVGASurface::nvga_unnamed_slot327(void *, void *, void *, void *, uint64_t, uint64_t, uint64_t, uint64_t)   // slot 327
{
    NVGA_NOT_YET("NVGASurface::nvga_unnamed_slot327");
    return 0;
}

nvga_ret_t NVGASurface::nvga_unnamed_slot333(void *, void *, void *, void *, uint64_t, uint64_t, uint64_t, uint64_t)   // slot 333
{
    NVGA_NOT_YET("NVGASurface::nvga_unnamed_slot333");
    return 0;
}

nvga_ret_t NVGA2DContext::blitCopy(IOAccelEvent*, IOAccelResource2*, IOAccelResource2*, IOAccel2DBlitRectStruc*, unsigned int)   // slot 360
{
    NVGA_NOT_YET("NVGA2DContext::blitCopy");
    return 0;
}

nvga_ret_t NVGA2DContext::blitFill(IOAccelEvent*, unsigned int, IOAccelResource2*, IOAccel2DBlitRectStruc*, unsigned int)   // slot 361
{
    NVGA_NOT_YET("NVGA2DContext::blitFill");
    return 0;
}

