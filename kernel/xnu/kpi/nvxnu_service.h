/*
 * XNU layer for NVIDIA's RM (K0f): the kext's two IOKit classes. XNU side only (Kernel.framework, no NVIDIA header).
 */
#ifndef NVXNU_SERVICE_H
#define NVXNU_SERVICE_H

/* IOPCIDevice is "deprecated: use PCIDriverKit" in the SDK; a kernel GPU driver has only this class. */
#pragma clang diagnostic ignored "-Wdeprecated-declarations"

#include <IOKit/IOService.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <kern/thread_call.h>

struct nvxnu_map;

/* Matches an NVIDIA display function and owns its device (nvxnu_service.cpp). The personality names it, and its
 * IOUserClientClass is XnuNvgRMT. */
class XnuNvgRM : public IOService {
    OSDeclareDefaultStructors(XnuNvgRM)

public:
    IOService *probe(IOService *provider, SInt32 *score) override;
    bool start(IOService *provider) override;
    void stop(IOService *provider) override;
    /* "nvgRmPointers" (include/nvg_rm_ptrs.h): NVGAccelerator's table, for kexts that cannot link against this one */
    IOReturn callPlatformFunction(const OSSymbol *functionName, bool waitForFunction, void *param1, void *param2,
                                  void *param3, void *param4) override;
    void *rmDevice() const { return device; }  /* nvxnu_device_probe's handle, NULL once stopped */
    bool serializeProperties(OSSerialize *s) const override;  /* K-UVM §10: refreshes xnvg-log on every read */
    void systemWillShutdown(IOOptionBits specifier) override;  /* D-K42 */
    IOReturn setPowerState(unsigned long ordinal, IOService *device) override;  /* system sleep: RM standby/resume */

private:
    static void worker(void *arg);  /* module start + device probe, off the boot path */
    void holdBoot();                  /* D-K43 */
    void releaseBoot(const char *why);
    void dropHoldCap();
    static void holdCapFired(thread_call_param_t p0, thread_call_param_t p1);
    void aspmApply();                 /* nvgaspm=1: L1 on both ends of the link (nvxnu_pcie.h) */
    void aspmUndo();                  /* the firmware's Link Control back, card first */
    void joinPower();                 /* once the GPU is probed */

    IOPCIDevice   *pci = nullptr;
    void          *device = nullptr;
    IOLock        *workerDone = nullptr;
    volatile bool  workerRunning = true;
    volatile bool  stopping = false;
    bool           shutdownDone = false;
    thread_call_t  holdCap = nullptr;
    volatile UInt32 holding = 0;
    /* ASPM: the functions whose Link Control was changed, with their offsets and old values; upstream port first */
    enum { kAspmMax = 9 };
    IOPCIDevice   *aspmDev[kAspmMax] = {};
    UInt8          aspmCap[kAspmMax] = {};
    UInt16         aspmOld[kAspmMax] = {};
    unsigned       aspmCount = 0;
    bool           pmJoined = false;   /* in the power tree under the PCI device (xnvgpm=0 keeps it out) */
    bool           asleep = false;
    /* the firmware's console picture (the Apple logo), copied before the RM touches the GPU, for NVGFramebuffer to show
     * on its first scanout instead of black ("nvgBootScreen" / "nvgBootScreenDone") */
    void snapshotBootScreen();
    IOBufferMemoryDescriptor *bootShot = nullptr;
    UInt32         bootW = 0, bootH = 0, bootPitch = 0;
};

/* One RMT connection (nvxnu_userclient.cpp): what an open file of /dev/nvidiactl (type 0) or /dev/nvidiaN (type 1)
 * is on Linux. */
class XnuNvgRMT : public IOUserClient {
    OSDeclareDefaultStructors(XnuNvgRMT)

public:
    bool initWithTask(task_t owningTask, void *securityID, UInt32 type, OSDictionary *properties) override;
    bool start(IOService *provider) override;
    IOReturn clientClose(void) override;
    void free(void) override;
    IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *args, IOExternalMethodDispatch *dispatch,
                            OSObject *target, void *reference) override;
    /* NVGA A8 §8.1: the XnuNvgRM that made this client for NVGAccelerator ("nvgRmNewClient"), whose carrier is then
     * the provider. Retained here, released in free, on every path (start failing included). Once, before start. */
    void setCreator(XnuNvgRM *rm);

private:
    bool enter(void);   /* false once closing */
    void leave(void);
    uint64_t mapRM(uint64_t length, uint64_t flags, uint64_t *address);  /* R5 */
    uint64_t unmapRM(uint64_t address);

    struct Mapping {
        Mapping          *next;
        void             *umap;     /* nvxnu_kpi_map_user's handle */
        struct nvxnu_map *rm;       /* what it maps, held until unmapped */
        uint64_t          address;
    };
    Mapping *maps = nullptr;        /* under lock */

    XnuNvgRM *creator = nullptr;    /* NVGA A8 §8.1; NULL on the direct open */
    task_t   task = nullptr;
    UInt32   kind = 0;
    void    *conn = nullptr;
    IOLock  *lock = nullptr;
    int      busy = 0;
    bool     closing = false;
};

#endif
