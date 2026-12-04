/*
 * NVGDisplay (D1): the kext's start and stop routines and the per-GPU nub NVGFramebuffer matches (D-D10).
 * XNU side only: Kernel.framework and nvgd_glue.h, no NVIDIA header.
 *
 * NVGDisplayDevice matches XnuNvgRM (NVGRM's IOService on the IOPCIDevice). Its properties are the contract agreed
 * with NVGFramebuffer: nvg-gpu-id (the gpu_id KAPI's enumerateGpus reports), nvg-kapi-version and nvg-display-abi.
 * The KAPI itself is a linked symbol, nvKmsKapiGetFunctionsTable, as nvidia-drm uses it on Linux.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <IOKit/IOService.h>
#include <IOKit/IOLib.h>
#include <mach/kmod.h>
#include "nvgd_glue.h"

#define NVGD_DISPLAY_ABI 1

class NVGDisplayDevice : public IOService {
    OSDeclareDefaultStructors(NVGDisplayDevice)

public:
    bool start(IOService *provider) override;
    void stop(IOService *provider) override;
};

OSDefineMetaClassAndStructors(NVGDisplayDevice, IOService)

static bool module_started;

bool NVGDisplayDevice::start(IOService *provider)
{
    unsigned int gpu_id = 0;
    IOService *pci;

    if (!module_started || !IOService::start(provider))
        return false;
    /* XnuNvgRM's provider is the GPU's IOPCIDevice, which NVGRM reports as os_device_ptr. */
    pci = provider->getProvider();
    if (pci == nullptr || !nvgd_gpu_id_for_os_device(pci, &gpu_id)) {
        IOLog("NVGDisplay: no NVGRM GPU for %s\n", provider->getName());
        IOService::stop(provider);
        return false;
    }
    setProperty("nvg-gpu-id", (unsigned long long)gpu_id, 32);
    setProperty("nvg-kapi-version", nvgd_kapi_version());
    setProperty("nvg-display-abi", (unsigned long long)NVGD_DISPLAY_ABI, 32);
    registerService();
    return true;
}

void NVGDisplayDevice::stop(IOService *provider)
{
    IOService::stop(provider);
}

/* The kext's start and stop routines (kmod_info, set by the bundle build). NVKMS loads once for every GPU, as
 * nvidia-modeset.ko does; IOKit stops every NVGDisplayDevice before the kext can unload. */
extern "C" kern_return_t nvgd_kext_start(kmod_info_t *ki, void *data)
{
    (void)ki;
    (void)data;
    if (nvgd_module_start() != 0) {
        IOLog("NVGDisplay: NVKMS did not start\n");
        return KERN_FAILURE;
    }
    module_started = true;
    return KERN_SUCCESS;
}

extern "C" kern_return_t nvgd_kext_stop(kmod_info_t *ki, void *data)
{
    (void)ki;
    (void)data;
    if (module_started) {
        module_started = false;
        nvgd_module_stop();
    }
    return KERN_SUCCESS;
}
