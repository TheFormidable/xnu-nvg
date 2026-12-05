// SPDX-License-Identifier: Apache-2.0
// NVGAccelerator A4, increment 2b (docs/NVGA-A4-superficies.md §9): the slots of NVGA's IOAccelResource2 and
// IOAccelVidMemory, which make NVGA the device cache of an IOSurface (page-off on a CPU lock, video memory from the
// nvga core's planes). Moved here from NVGAccelerator.cpp unchanged; their vtables stay in NVGAccelerator.o, where
// OSDefineMetaClassAndStructors puts them (check_vtable_obj.py --obj).
#include "NVGAccelerator.h"

nvga_ret_t NVGAResource::rebuildPagingBuffer()   // slot 58
{
    NVGA_NOT_YET("NVGAResource::rebuildPagingBuffer");
    return 0;
}

nvga_ret_t NVGAResource::getLevelOffset(unsigned char, unsigned char, int*)   // slot 60
{
    NVGA_NOT_YET("NVGAResource::getLevelOffset");
    return 0;
}

nvga_ret_t NVGAResource::getBackingLevelOffset(unsigned char, unsigned char, int*)   // slot 61
{
    NVGA_NOT_YET("NVGAResource::getBackingLevelOffset");
    return 0;
}

nvga_ret_t NVGAResource::calculateIOSurfaceDeviceCacheVRAMBytes(unsigned long long*, unsigned long long*)   // slot 62
{
    NVGA_NOT_YET("NVGAResource::calculateIOSurfaceDeviceCacheVRAMBytes");
    return 0;
}

nvga_ret_t NVGAResource::addToAperture()   // slot 63
{
    NVGA_NOT_YET("NVGAResource::addToAperture");
    return 0;
}

nvga_ret_t NVGAResource::removeFromAperture()   // slot 64
{
    NVGA_SLOT("NVGAResource::removeFromAperture");   // nothing is ever added (addToAperture refuses)
    return 0;
}

nvga_ret_t NVGAResource::getApertureMemoryDescriptor(unsigned long long*)   // slot 65
{
    NVGA_NOT_YET("NVGAResource::getApertureMemoryDescriptor");
    return 0;
}

nvga_ret_t NVGAVidMemory::getPhysicalSegment(unsigned long long, unsigned long long*)   // slot 43
{
    NVGA_NOT_YET("NVGAVidMemory::getPhysicalSegment");
    return 0;
}

nvga_ret_t NVGAVidMemory::allocPhysical()   // slot 61
{
    NVGA_NOT_YET("NVGAVidMemory::allocPhysical");   // no VRAM through the family in A3m (§4)
    return 0;
}

nvga_ret_t NVGAVidMemory::deallocPhysical()   // slot 62
{
    NVGA_SLOT("NVGAVidMemory::deallocPhysical");   // nothing is ever allocated (allocPhysical refuses, §4)
    return 0;
}
