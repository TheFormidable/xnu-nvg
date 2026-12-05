// SPDX-License-Identifier: Apache-2.0
// NVGAccelerator P5 (docs/NVGA-A4-superficies.md §12): the family's event machine and memory map slots, moved here
// unchanged from NVGAccelerator.cpp; P5 gives them their behaviour in this file.
#include "NVGAccelerator.h"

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
