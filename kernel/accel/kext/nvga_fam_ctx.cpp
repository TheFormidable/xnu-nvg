// SPDX-License-Identifier: GPL-3.0-only
// Provenance: NVGA A8 (2508c38b:docs/historico/diseno/NVGA-A8-sala-limpia.md), written from the clean-room specification (spec 03 §8) and
// NVGA's own code only.
//
// NVGA A8: the GL, CL and video contexts (nvga_fam.h). Compiles on the cloud's host stubs as well as with the Mac SDK;
// host_check.sh checks their vtables against the family's, slot for slot.
#include "NVGAccelerator.h"
#include "nvga_fam.h"
#include "nvga_fam_ioreturn.h"

OSDefineMetaClassAndStructors(NVGAGLContext, IOAccelGLContext2)
OSDefineMetaClassAndStructors(NVGACLContext, IOAccelCLContext2)
OSDefineMetaClassAndStructors(NVGAVideoContext, IOAccelVideoContext2)

// The GL context's slots that Tahoe left pure and unused (spec 03 §8): nothing is done, 0 is answered, and the call is
// counted and logged once. A drawable is never put on a GPU channel: there is no family channel in NVGA.
nvga_ret_t NVGAGLContext::addDrawableToChannel(IOAccelDrawable2*)   // slot 360
{
    NVGA_NOT_YET("NVGAGLContext::addDrawableToChannel (no family channel)");
    return 0;
}

nvga_ret_t NVGAGLContext::removeDrawableFromChannel(IOAccelDrawable2*)   // slot 361
{
    NVGA_NOT_YET("NVGAGLContext::removeDrawableFromChannel (no family channel)");
    return 0;
}

nvga_ret_t NVGAGLContext::setCompatibleSurfaceMode(unsigned long long*, unsigned long long, int)   // slot 362
{
    // Nothing is set, so success would be a lie: unsupported (integrator's review of #92).
    NVGA_NOT_YET("NVGAGLContext::setCompatibleSurfaceMode");
    return NVGA_IOR_UNSUPPORTED;
}

nvga_ret_t NVGAGLContext::get_temp_allocation_info(IOAccelDrawable2*, unsigned int *a, unsigned int *b)   // slot 365
{
    // No temporary allocation exists: both outputs are zeroed and the call is refused, so no caller reads garbage
    // after a success (integrator's review of #92).
    if (a) *a = 0;
    if (b) *b = 0;
    NVGA_NOT_YET("NVGAGLContext::get_temp_allocation_info");
    return NVGA_IOR_UNSUPPORTED;
}
