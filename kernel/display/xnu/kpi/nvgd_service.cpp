/*
 * NVGDisplay (D1): the kext's start and stop routines and the per-GPU nub NVGFramebuffer matches (D-D10).
 * XNU side only: Kernel.framework and nvgd_glue.h, no NVIDIA header.
 *
 * NVGDisplayDevice matches XnuNvgRM (NVGRM's IOService on the IOPCIDevice). Its properties are the contract agreed
 * with NVGFramebuffer: nvg-gpu-id (the gpu_id KAPI's enumerateGpus reports), nvg-kapi-version and nvg-display-abi.
 * The KAPI itself is a linked symbol, nvKmsKapiGetFunctionsTable, as nvidia-drm uses it on Linux.
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <IOKit/IOService.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <mach/kmod.h>
#include "nvgd_glue.h"

#define NVGD_DISPLAY_ABI 1

class NVGDisplayDevice : public IOService {
    OSDeclareDefaultStructors(NVGDisplayDevice)

public:
    bool start(IOService *provider) override;
    void stop(IOService *provider) override;
    IOReturn callPlatformFunction(const OSSymbol *functionName, bool waitForFunction,
                                  void *param1, void *param2, void *param3, void *param4) override;
    bool serializeProperties(OSSerialize *s) const override;
    IOReturn message(UInt32 type, IOService *provider, void *argument) override;

private:
    unsigned int fGpuId;
    bool fReady;
};

OSDefineMetaClassAndStructors(NVGDisplayDevice, IOService)

/* D-D13: NVKMS starts on the first nub start, not in the kext's start routine. kmod start runs with kext loading
 * held (a hang there stopped the first K1 boot, D-K23), and nvKmsModuleLoad calls the RM; IOService::start runs on
 * the matching thread instead. Once tried, never retried: a failure is logged once and every nub refuses. */
static IOLock *module_lock;
static volatile bool module_started;
static bool module_tried;

static bool module_ensure(void)
{
    bool ok;

    if (module_lock == nullptr)
        return false;
    IOLockLock(module_lock);
    if (!module_tried) {
        module_tried = true;
        if (nvgd_module_start() == 0)
            module_started = true;
        else
            IOLog("NVGDisplay: NVKMS did not start\n");
    }
    ok = module_started;
    IOLockUnlock(module_lock);
    return ok;
}

bool NVGDisplayDevice::start(IOService *provider)
{
    unsigned int gpu_id = 0;
    IOService *pci;

    if (!module_ensure() || !IOService::start(provider))
        return false;
    /* XnuNvgRM's provider is the GPU's IOPCIDevice, which NVGRM reports as os_device_ptr. */
    pci = provider->getProvider();
    if (pci == nullptr || !nvgd_gpu_id_for_os_device(pci, &gpu_id)) {
        IOLog("NVGDisplay: no NVGRM GPU for %s\n", provider->getName());
        IOService::stop(provider);
        return false;
    }
    fGpuId = gpu_id;
    if (!setProperty("nvg-gpu-id", (unsigned long long)gpu_id, 32) ||
        !setProperty("nvg-kapi-version", nvgd_kapi_version()) ||
        !setProperty("nvg-display-abi", (unsigned long long)NVGD_DISPLAY_ABI, 32)) {
        IOService::stop(provider);
        return false;
    }
    __atomic_store_n(&fReady, true, __ATOMIC_RELEASE);
    registerService();
    /* D-D14: NVKMS's console restore, on the console thread (it opens the GPU) */
    setProperty("nvg-console", (unsigned long long)nvgd_console_start(gpu_id), 32);
    return true;
}

/* System sleep: XnuNvgRM's notes before its standby and after its resume reach the framebuffers on this nub (they
 * must stop committing before the RM sleeps and re-light only once it is back). Same values in the three kexts. */
#define kNVGMessageGPUWillSleep iokit_vendor_specific_msg(0x4e01)
#define kNVGMessageGPUDidWake   iokit_vendor_specific_msg(0x4e02)

IOReturn NVGDisplayDevice::message(UInt32 type, IOService *provider, void *argument)
{
    if (type == kNVGMessageGPUWillSleep || type == kNVGMessageGPUDidWake)
        return messageClients(type, argument);
    return IOService::message(type, provider, argument);
}

void NVGDisplayDevice::stop(IOService *provider)
{
    __atomic_store_n(&fReady, false, __ATOMIC_RELEASE);
    IOService::stop(provider);
}

/* D-D12: NVGFramebuffer (auxiliary collection, cannot link against NVGDisplay) asks the nub for the KAPI entry
 * points: callPlatformFunction("nvgDisplayPointers", false, struct nvgd_display_ptrs *, 0, 0, 0). */
IOReturn NVGDisplayDevice::callPlatformFunction(const OSSymbol *functionName, bool waitForFunction,
                                                void *param1, void *param2, void *param3, void *param4)
{
    if (functionName != nullptr && functionName->isEqualTo("nvgDisplayPointers")) {
        if (!param1) return kIOReturnBadArgument;
        if (!module_started || !__atomic_load_n(&fReady, __ATOMIC_ACQUIRE))
            return kIOReturnNotReady;
        return nvgd_display_ptrs_fill((struct nvgd_display_ptrs *)param1) ? kIOReturnSuccess : kIOReturnUnsupported;
    }
    if (functionName != nullptr && functionName->isEqualTo("nvgDisplayFlipNotifier")) {   /* flip completion */
        if (!param1) return kIOReturnBadArgument;
        if (!module_started || !__atomic_load_n(&fReady, __ATOMIC_ACQUIRE))
            return kIOReturnNotReady;
        return nvgd_display_flip_notifier_fill((struct nvgd_display_flip_notifier *)param1) ? kIOReturnSuccess
                                                                                          : kIOReturnUnsupported;
    }
    if (functionName != nullptr && functionName->isEqualTo("nvgDisplayMemRM")) {   /* RM handles of KAPI memory */
        if (!param1) return kIOReturnBadArgument;
        if (!module_started || !__atomic_load_n(&fReady, __ATOMIC_ACQUIRE))
            return kIOReturnNotReady;
        return nvgd_display_mem_rm_fill((struct nvgd_display_mem_rm *)param1) ? kIOReturnSuccess : kIOReturnBadArgument;
    }
    return IOService::callPlatformFunction(functionName, waitForFunction, param1, param2, param3, param4);
}

/* D-D15: what ioreg shows is refreshed on every read: the console state now, the layer's counters and its log
 * ring (nvg-log), so a boot can be read back without the unified log. */
#define NVGD_LOG_PROP_SIZE 32769u
bool NVGDisplayDevice::serializeProperties(OSSerialize *s) const
{
    NVGDisplayDevice *self = const_cast<NVGDisplayDevice *>(this);
    struct nvgd_stats st;
    char *buf;

    if (!__atomic_load_n(&fReady, __ATOMIC_ACQUIRE))
        return IOService::serializeProperties(s);
    self->setProperty("nvg-console", (unsigned long long)nvgd_console_state(fGpuId), 32);
    nvgd_get_stats(&st);
    self->setProperty("nvg-rm-calls", st.rm_calls, 64);
    self->setProperty("nvg-bar1-live", (unsigned long long)st.bar1_live, 32);
    self->setProperty("nvg-ref-timers-dropped", st.ref_timers_dropped, 64);
    buf = (char *)IOMalloc(NVGD_LOG_PROP_SIZE);
    if (buf != nullptr) {
        nvgd_log_copy(buf, NVGD_LOG_PROP_SIZE);
        self->setProperty("nvg-log", buf);
        IOFree(buf, NVGD_LOG_PROP_SIZE);
    }
    return IOService::serializeProperties(s);
}

/* The kext's start and stop routines (kmod_info, set by the bundle build): only the lock here (D-D13). NVKMS loads
 * once for every GPU, as nvidia-modeset.ko does; IOKit stops every NVGDisplayDevice before the kext can unload. */
extern "C" kern_return_t nvgd_kext_start(kmod_info_t *ki, void *data)
{
    (void)ki;
    (void)data;
    nvgd_log_init();
    module_lock = IOLockAlloc();
    return module_lock != nullptr ? KERN_SUCCESS : KERN_FAILURE;
}

extern "C" kern_return_t nvgd_kext_stop(kmod_info_t *ki, void *data)
{
    (void)ki;
    (void)data;
    if (module_started) {
        module_started = false;
        nvgd_module_stop();
    }
    module_tried = false;
    if (module_lock != nullptr)
        IOLockFree(module_lock);
    module_lock = nullptr;
    nvgd_log_fini();
    return KERN_SUCCESS;
}
