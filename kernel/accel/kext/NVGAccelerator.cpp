// SPDX-License-Identifier: Apache-2.0
// NVGAccelerator, fases A2 y A3m: definitions of the family slots NVGA must provide (docs/NVGA-A3m-metal.md §3).
// Every slot is counted (NVGA_SLOT / NVGA_NOT_YET, published as "nvga-slots"). A slot A3m does not implement refuses
// with 0 (NULL / false / no bits) and says so once: nothing here pretends to have done GPU work. In A3m the family's
// channels carry no GPU work at all: Metal's GPU work goes through NVIDIA's Vulkan driver over RMT.
#include "NVGAccelerator.h"
#include "nvga_selstat.h"
#include "nvga_abi.h"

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
OSDefineMetaClassAndStructors(NVGADevice, IOAccelDevice2)
OSDefineMetaClassAndStructors(NVGASharedUserClient, IOAccelSharedUserClient2)
OSDefineMetaClassAndStructors(NVGACommandQueue, IOAccelCommandQueue)

struct nvga_slot_stat *volatile nvgak::slot_list;

nvga_ret_t NVGAccelerator::getStampMemory(unsigned int *count)   // slot 271
{
    NVGA_SLOT("NVGAccelerator::getStampMemory");
    return nvgak::stamp_memory(this, count);
}

nvga_ret_t NVGAccelerator::newEventMachine()   // slot 273: the family initialises it
{
    NVGA_SLOT("NVGAccelerator::newEventMachine");
    return (nvga_ret_t) (uintptr_t) OSTypeAlloc(NVGAEventMachine);
}

nvga_ret_t NVGAccelerator::createUserGPUTask()   // slot 307
{
    NVGA_SLOT("NVGAccelerator::createUserGPUTask");
    return (nvga_ret_t) (uintptr_t) nvgak::new_task(this);
}

// The family's IOAccelConfig (0x70 bytes; the family pre-fills it and reads it back for the device's limits and caps).
// The values are those the fork's NVAccel measured and ships for NVIDIA GPUs on this family (nvrm-accel.cpp,
// populateAccelConfig): name, flags 0x30844300, caps 15, 16384x16384 textures. Field meanings beyond that are the
// fork's findings; NVGA writes the same bytes and nothing else, and refuses a buffer that would cross its page.
nvga_ret_t NVGAccelerator::populateAccelConfig(IOAccelConfig *c)   // slot 310
{
    NVGA_SLOT("NVGAccelerator::populateAccelConfig");
    uint8_t *p = reinterpret_cast<uint8_t *>(c);
    if (!p || ((uintptr_t) p & 0xfff) + 0x70 > 0x1000)
        return 0;
    static const char kName[] = "NVGAccelerator";
    *(uint64_t *) (p + 0x00) = (uint64_t) (uintptr_t) kName;
    *(uint32_t *) (p + 0x08) = 0x30844300u;
    *(uint32_t *) (p + 0x0c) = 15u;
    *(uint32_t *) (p + 0x18) = 8u;
    *(uint32_t *) (p + 0x28) = 1u;            // display heads: none driven in A3m; the fork writes its head count
    *(uint32_t *) (p + 0x30) = 0x40004000u;   // 16384 x 16384
    *(uint32_t *) (p + 0x34) = 0x00008000u;
    *(uint32_t *) (p + 0x38) = 0x00008000u;
    *(uint8_t *) (p + 0x44) = 0;
    *(uint8_t *) (p + 0x46) = 1;
    *(uint8_t *) (p + 0x47) = 1;
    *(uint64_t *) (p + 0x48) = 0x0000001F0000000FULL;
    *(uint64_t *) (p + 0x50) = 0x7FFFFFFF0000001FULL;
    *(uint64_t *) (p + 0x58) = 0x0000000C00000000ULL;
    *(uint32_t *) (p + 0x64) = 0x4Bu;
    return 0;
}

nvga_ret_t NVGAccelerator::configureDevice(IOPCIDevice*)   // slot 312: NVGRM's RM already owns the card
{
    NVGA_SLOT("NVGAccelerator::configureDevice");
    return 1;
}

nvga_ret_t NVGAccelerator::teardownDevice(IOPCIDevice*)   // slot 313: nothing configured, nothing to undo
{
    NVGA_SLOT("NVGAccelerator::teardownDevice");
    return 0;
}

nvga_ret_t NVGAccelerator::createKernelGPUTask()   // slot 314
{
    NVGA_SLOT("NVGAccelerator::createKernelGPUTask");
    return (nvga_ret_t) (uintptr_t) nvgak::new_task(this);
}

nvga_ret_t NVGAccelerator::newDisplayMachine()   // slot 320
{
    NVGA_SLOT("NVGAccelerator::newDisplayMachine");
    return (nvga_ret_t) (uintptr_t) OSTypeAlloc(NVGADisplayMachine);
}

nvga_ret_t NVGAccelerator::newGLContext()   // slot 324
{
    NVGA_NOT_YET("NVGAccelerator::newGLContext (D-A10)");
    return 0;
}

nvga_ret_t NVGAccelerator::newCLContext()   // slot 325
{
    NVGA_NOT_YET("NVGAccelerator::newCLContext (D-A10)");
    return 0;
}

nvga_ret_t NVGAccelerator::newSurface()   // slot 326
{
    NVGA_SLOT("NVGAccelerator::newSurface");
    return (nvga_ret_t) (uintptr_t) OSTypeAlloc(NVGASurface);
}

nvga_ret_t NVGAccelerator::new2DContext()   // slot 327
{
    NVGA_SLOT("NVGAccelerator::new2DContext");
    return (nvga_ret_t) (uintptr_t) OSTypeAlloc(NVGA2DContext);
}

// A4, "nvga-selectors" (nvga_selstat.h). The family's newUserClient makes every client of the accelerator, by type:
// counted with its result, whoever opens it (the display pipe, SurfaceMTL, GL drawable and memory info clients, which
// the family allocates itself, are seen only here). Nothing is changed: the family's own call, its own result.
// NVGA's own types (0x4e47xxxx, nvga_abi.h) never reach the family: NVGA makes its own user client (nvga_surf.cpp).
// They live here, in the accelerator, because a sandboxed app may open a client of an IOAccelerator and of nothing
// else (NVGA-0 §2.5).
IOReturn NVGAccelerator::newUserClient(task *owner, void *security, unsigned int type, IOUserClient **handler)   // slot 239
{
    if ((type & NVGA_UC_TYPE_MASK) == NVGA_UC_TYPE_BASE) {
        IOReturn n = nvgak::new_client(this, owner, security, type, handler);
        nvgak::count_call(NVGA_UC_NVGA, NVGA_SELSTAT_OPEN | (type & 0xffffu), n);
        return n;
    }
    IOReturn r = IOGraphicsAccelerator2::newUserClient(owner, security, type, handler);
    nvgak::count_call(NVGA_UC_OPEN, type, r);
    return r;
}

// The family's factories (operator new and the constructor, nothing else: IOGraphicsAccelerator2::newDevice on 25G342
// is `new IOAccelDevice2`, 0x188 bytes) with NVGA's subclass, which is the family class plus a counting externalMethod.
nvga_ret_t NVGAccelerator::newDevice()   // slot 323
{
    NVGA_SLOT("NVGAccelerator::newDevice");
    return (nvga_ret_t) (uintptr_t) OSTypeAlloc(NVGADevice);
}

nvga_ret_t NVGAccelerator::newSharedUserClient()   // slot 322
{
    NVGA_SLOT("NVGAccelerator::newSharedUserClient");
    return (nvga_ret_t) (uintptr_t) OSTypeAlloc(NVGASharedUserClient);
}

nvga_ret_t NVGAccelerator::newCommandQueue()   // slot 348
{
    NVGA_SLOT("NVGAccelerator::newCommandQueue");
    return (nvga_ret_t) (uintptr_t) OSTypeAlloc(NVGACommandQueue);
}

#define NVGA_COUNTED(cls, base, kind) \
    IOReturn cls::externalMethod(unsigned int selector, IOExternalMethodArguments *args, \
                                 IOExternalMethodDispatch *dispatch, OSObject *target, void *reference) \
    { \
        IOReturn r = base::externalMethod(selector, args, dispatch, target, reference); \
        nvgak::count_call(kind, selector, r); \
        return r; \
    }
NVGA_COUNTED(NVGADevice, IOAccelDevice2, NVGA_UC_DEVICE)
NVGA_COUNTED(NVGASharedUserClient, IOAccelSharedUserClient2, NVGA_UC_SHARED)
NVGA_COUNTED(NVGACommandQueue, IOAccelCommandQueue, NVGA_UC_QUEUE)
NVGA_COUNTED(NVGASurface, IOAccelLegacySurface, NVGA_UC_SURFACE)
NVGA_COUNTED(NVGA2DContext, IOAccel2DContext2, NVGA_UC_2D)

nvga_ret_t NVGAccelerator::newVideoContext()   // slot 328
{
    NVGA_NOT_YET("NVGAccelerator::newVideoContext (D-A10)");
    return 0;
}

nvga_ret_t NVGAccelerator::newSysMemory()   // slot 332
{
    NVGA_SLOT("NVGAccelerator::newSysMemory");
    return (nvga_ret_t) (uintptr_t) OSTypeAlloc(NVGASysMemory);
}

nvga_ret_t NVGAccelerator::newVidMemory()   // slot 333
{
    NVGA_SLOT("NVGAccelerator::newVidMemory");
    return (nvga_ret_t) (uintptr_t) OSTypeAlloc(NVGAVidMemory);
}

nvga_ret_t NVGAccelerator::newResource()   // slot 334
{
    NVGA_SLOT("NVGAccelerator::newResource");
    return (nvga_ret_t) (uintptr_t) OSTypeAlloc(NVGAResource);
}

nvga_ret_t NVGAccelerator::newMemoryMap()   // slot 337
{
    NVGA_SLOT("NVGAccelerator::newMemoryMap");
    return (nvga_ret_t) (uintptr_t) OSTypeAlloc(NVGAMemoryMap);
}

// The stamp of a family event, written by the CPU. That is right only because no family channel carries GPU work in
// A3m (the family has no work of NVGA's to wait for); when NVGA's copy channel exists (D-A12), its stamps will be
// written by that channel's semaphore release, after the work.
nvga_ret_t NVGAEventMachine::writeStamp(int index, vendevtCommandRec*, unsigned int value)   // slot 84
{
    NVGA_SLOT("NVGAEventMachine::writeStamp");
    NVGAccelerator *a = nvgak::accelerator();
    if (!a || !a->stamp_base || index < 0 || (uint32_t) index >= a->stamp_count)
        return 0;
    a->stamp_base[index] = value;
    return 0;
}

nvga_ret_t NVGAEventMachine::prepareBarrier(vendevtBarrierRec*)   // slot 85
{
    NVGA_SLOT("NVGAEventMachine::prepareBarrier");   // no GPU work to order in A3m
    return 0;
}

nvga_ret_t NVGAEventMachine::completeBarrier(vendevtBarrierRec*)   // slot 86
{
    NVGA_SLOT("NVGAEventMachine::completeBarrier");   // no GPU work to order in A3m
    return 0;
}

nvga_ret_t NVGAEventMachine::writeBarrierElement(vendevtBarrierRec*, int, unsigned int)   // slot 87
{
    NVGA_SLOT("NVGAEventMachine::writeBarrierElement");   // no GPU work to order in A3m
    return 0;
}

nvga_ret_t NVGADisplayMachine::displayModeWillChange()   // slot 269: no display driven (A5)
{
    NVGA_SLOT("NVGADisplayMachine::displayModeWillChange");
    return 1;
}

nvga_ret_t NVGADisplayMachine::displayModeDidChange()   // slot 270
{
    NVGA_SLOT("NVGADisplayMachine::displayModeDidChange");
    return 1;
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

nvga_ret_t NVGAMemoryMap::commitIntoGPUPageTable()   // slot 46
{
    NVGA_NOT_YET("NVGAMemoryMap::commitIntoGPUPageTable");
    return 0;
}

nvga_ret_t NVGAMemoryMap::releaseFromGPUPageTable()   // slot 47
{
    NVGA_SLOT("NVGAMemoryMap::releaseFromGPUPageTable");   // nothing is ever committed in A3m
    return 0;
}

nvga_ret_t NVGAMemoryMap::updateGPUPageTable()   // slot 48
{
    NVGA_NOT_YET("NVGAMemoryMap::updateGPUPageTable");
    return 0;
}
