// SPDX-License-Identifier: Apache-2.0
// NVGAccelerator, fase A2: definitions of the family slots NVGA must provide. Factories return NVGA objects (the
// family only reaches them after start(), which A2 never lets happen: nvga_gate.cpp). Every other slot logs once and
// refuses with 0 (NULL / false / no bits): nothing here pretends to have done GPU work. A3+ replaces them one by one.
#include "NVGAccelerator.h"

OSDefineMetaClassAndStructors(NVGAccelerator, IOGraphicsAccelerator2)
OSDefineMetaClassAndStructors(NVGAEventMachine, IOAccelEventMachineFast2)
OSDefineMetaClassAndStructors(NVGADisplayMachine, IOAccelLegacyDisplayMachine)
OSDefineMetaClassAndStructors(NVGASurface, IOAccelLegacySurface)
OSDefineMetaClassAndStructors(NVGA2DContext, IOAccel2DContext2)
OSDefineMetaClassAndStructors(NVGAResource, IOAccelResource2)
OSDefineMetaClassAndStructors(NVGAVidMemory, IOAccelVidMemory)
OSDefineMetaClassAndStructors(NVGASysMemory, IOAccelSysMemory)
OSDefineMetaClassAndStructors(NVGAMemoryMap, IOAccelMemoryMap)
OSDefineMetaClassAndStructors(NVGATask, IOAccelTask)

nvga_ret_t NVGAccelerator::getStampMemory(unsigned int*)   // slot 271
{
    NVGA_NOT_YET("NVGAccelerator::getStampMemory");
    return 0;
}

nvga_ret_t NVGAccelerator::newEventMachine()   // slot 273
{
    return (nvga_ret_t) (uintptr_t) OSTypeAlloc(NVGAEventMachine);
}

nvga_ret_t NVGAccelerator::createUserGPUTask()   // slot 307
{
    return (nvga_ret_t) (uintptr_t) OSTypeAlloc(NVGATask);
}

nvga_ret_t NVGAccelerator::populateAccelConfig(IOAccelConfig*)   // slot 310
{
    NVGA_NOT_YET("NVGAccelerator::populateAccelConfig");
    return 0;
}

nvga_ret_t NVGAccelerator::configureDevice(IOPCIDevice*)   // slot 312
{
    NVGA_NOT_YET("NVGAccelerator::configureDevice");
    return 0;
}

nvga_ret_t NVGAccelerator::teardownDevice(IOPCIDevice*)   // slot 313
{
    NVGA_NOT_YET("NVGAccelerator::teardownDevice");
    return 0;
}

nvga_ret_t NVGAccelerator::createKernelGPUTask()   // slot 314
{
    return (nvga_ret_t) (uintptr_t) OSTypeAlloc(NVGATask);
}

nvga_ret_t NVGAccelerator::newDisplayMachine()   // slot 320
{
    return (nvga_ret_t) (uintptr_t) OSTypeAlloc(NVGADisplayMachine);
}

nvga_ret_t NVGAccelerator::newGLContext()   // slot 324
{
    IOLog("NVGA: newGLContext rechazado (D-A10: OpenGL no se ofrece)\n");
    return 0;
}

nvga_ret_t NVGAccelerator::newCLContext()   // slot 325
{
    IOLog("NVGA: newCLContext rechazado (D-A10: OpenCL no se ofrece)\n");
    return 0;
}

nvga_ret_t NVGAccelerator::newSurface()   // slot 326
{
    return (nvga_ret_t) (uintptr_t) OSTypeAlloc(NVGASurface);
}

nvga_ret_t NVGAccelerator::new2DContext()   // slot 327
{
    return (nvga_ret_t) (uintptr_t) OSTypeAlloc(NVGA2DContext);
}

nvga_ret_t NVGAccelerator::newVideoContext()   // slot 328
{
    IOLog("NVGA: newVideoContext rechazado (D-A10: vídeo por este camino no se ofrece)\n");
    return 0;
}

nvga_ret_t NVGAccelerator::newSysMemory()   // slot 332
{
    return (nvga_ret_t) (uintptr_t) OSTypeAlloc(NVGASysMemory);
}

nvga_ret_t NVGAccelerator::newVidMemory()   // slot 333
{
    return (nvga_ret_t) (uintptr_t) OSTypeAlloc(NVGAVidMemory);
}

nvga_ret_t NVGAccelerator::newResource()   // slot 334
{
    return (nvga_ret_t) (uintptr_t) OSTypeAlloc(NVGAResource);
}

nvga_ret_t NVGAccelerator::newMemoryMap()   // slot 337
{
    return (nvga_ret_t) (uintptr_t) OSTypeAlloc(NVGAMemoryMap);
}

nvga_ret_t NVGAEventMachine::writeStamp(int, vendevtCommandRec*, unsigned int)   // slot 84
{
    NVGA_NOT_YET("NVGAEventMachine::writeStamp");
    return 0;
}

nvga_ret_t NVGAEventMachine::prepareBarrier(vendevtBarrierRec*)   // slot 85
{
    NVGA_NOT_YET("NVGAEventMachine::prepareBarrier");
    return 0;
}

nvga_ret_t NVGAEventMachine::completeBarrier(vendevtBarrierRec*)   // slot 86
{
    NVGA_NOT_YET("NVGAEventMachine::completeBarrier");
    return 0;
}

nvga_ret_t NVGAEventMachine::writeBarrierElement(vendevtBarrierRec*, int, unsigned int)   // slot 87
{
    NVGA_NOT_YET("NVGAEventMachine::writeBarrierElement");
    return 0;
}

nvga_ret_t NVGADisplayMachine::displayModeWillChange()   // slot 269
{
    NVGA_NOT_YET("NVGADisplayMachine::displayModeWillChange");
    return 0;
}

nvga_ret_t NVGADisplayMachine::displayModeDidChange()   // slot 270
{
    NVGA_NOT_YET("NVGADisplayMachine::displayModeDidChange");
    return 0;
}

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
    NVGA_NOT_YET("NVGAResource::removeFromAperture");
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
    NVGA_NOT_YET("NVGAVidMemory::allocPhysical");
    return 0;
}

nvga_ret_t NVGAVidMemory::deallocPhysical()   // slot 62
{
    NVGA_NOT_YET("NVGAVidMemory::deallocPhysical");
    return 0;
}

nvga_ret_t NVGAMemoryMap::commitIntoGPUPageTable()   // slot 46
{
    NVGA_NOT_YET("NVGAMemoryMap::commitIntoGPUPageTable");
    return 0;
}

nvga_ret_t NVGAMemoryMap::releaseFromGPUPageTable()   // slot 47
{
    NVGA_NOT_YET("NVGAMemoryMap::releaseFromGPUPageTable");
    return 0;
}

nvga_ret_t NVGAMemoryMap::updateGPUPageTable()   // slot 48
{
    NVGA_NOT_YET("NVGAMemoryMap::updateGPUPageTable");
    return 0;
}
