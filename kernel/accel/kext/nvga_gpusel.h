// GPU selection diagnostics (kernel/gpusel/docs/GPUSEL-00-diseno.md): census of the machine's GPUs, the NVGSel policy's
// answer, published as read-only properties of the accelerator. It changes nothing the stack does today.
#pragma once
#include <IOKit/IOService.h>
#include <IOKit/pci/IOPCIDevice.h>

namespace nvgak {
void gpusel_publish(IOService *accel, IOPCIDevice *pci);
}
