// SPDX-License-Identifier: Apache-2.0
// NVGA 0.6.18: the AppleGraphicsDeviceControl (AGDC) object of the NVIDIA GPU.
//
// CoreDisplay maps each IOFramebuffer to a display pipe from the map IOPresentment builds, and IOPresentment builds it
// by asking the GPU's AGDC object for its vendor and its framebuffers. Without one it logs "Unable to get AGDC
// information" and CoreDisplay "Unable to find display pipe for IOFB service": frames then take the legacy surface path
// and the pipe only sees gamma transactions (K1 12-11, black screen). NullMoth's fork solves it the same way
// (kexts/NVRMAGDC); no code is copied.
//
// The class below is Apple's as this macOS has it (24H241 SystemKC): 0x110 bytes; after IOService's slots, a pure
// vendor_doDeviceAttribute, the overload that forwards to it, and eight reserved ones.
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOLib.h>
#include <IOKit/pci/IOPCIDevice.h>
#include "nvga_agdc.h"

struct AGDCClientState_t;

class AppleGraphicsDeviceControl : public IOService
{
    OSDeclareDefaultStructors(AppleGraphicsDeviceControl)
    uint8_t _private[0x110 - sizeof(IOService)];
public:
    bool start(IOService *provider) override;
    void stop(IOService *provider) override;
    bool terminate(IOOptionBits options) override;
    IOReturn message(UInt32 type, IOService *provider, void *argument) override;
    IOReturn newUserClient(task_t task, void *securityID, UInt32 type, OSDictionary *properties,
                           IOUserClient **handler) override;
    virtual IOReturn vendor_doDeviceAttribute(unsigned int cmd, unsigned long *in, unsigned long inSize,
                                              unsigned long *out, unsigned long *outSize, IOExternalMethodArguments *args) = 0;
    virtual IOReturn vendor_doDeviceAttribute(unsigned int cmd, unsigned long *in, unsigned long inSize,
                                              unsigned long *out, unsigned long *outSize, AGDCClientState_t *state);
    virtual void _RESERVEDAppleGraphicsDeviceControl0();
    virtual void _RESERVEDAppleGraphicsDeviceControl1();
    virtual void _RESERVEDAppleGraphicsDeviceControl2();
    virtual void _RESERVEDAppleGraphicsDeviceControl3();
    virtual void _RESERVEDAppleGraphicsDeviceControl4();
    virtual void _RESERVEDAppleGraphicsDeviceControl5();
    virtual void _RESERVEDAppleGraphicsDeviceControl6();
    virtual void _RESERVEDAppleGraphicsDeviceControl7();
};
static_assert(sizeof(AppleGraphicsDeviceControl) == 0x110, "AppleGraphicsDeviceControl is 0x110 bytes");

#pragma pack(push, 1)
struct nvga_agdc_vendor {          // command 1
    uint32_t version;
    char     vendor[0x20];
    uint32_t vendor_id;
    uint32_t vendor_class;
};
struct nvga_agdc_gpu {             // command 0x980
    uint64_t port_mask;
    uint64_t port_features[3];
    uint32_t counts[4];
    uint32_t max_framebuffers;
    IOService *pci;
    IOService *framebuffer[20];
};
#pragma pack(pop)
static_assert(sizeof(nvga_agdc_vendor) == 0x2c, "AGDC vendor info is 0x2c bytes");
static_assert(sizeof(nvga_agdc_gpu) == 0xdc, "AGDC GPU capability is 0xdc bytes");

class NVGADeviceControl : public AppleGraphicsDeviceControl
{
    OSDeclareDefaultStructors(NVGADeviceControl)
public:
    IOService *pci;
    IOService *fb;
    uint32_t calls, refused;
    using AppleGraphicsDeviceControl::vendor_doDeviceAttribute;
    IOReturn vendor_doDeviceAttribute(unsigned int cmd, unsigned long *in, unsigned long inSize, unsigned long *out,
                                      unsigned long *outSize, IOExternalMethodArguments *args) override;
};
OSDefineMetaClassAndStructors(NVGADeviceControl, AppleGraphicsDeviceControl)

IOReturn NVGADeviceControl::vendor_doDeviceAttribute(unsigned int cmd, unsigned long *, unsigned long inSize,
                                                     unsigned long *out, unsigned long *outSize, IOExternalMethodArguments *)
{
    setProperty("nvga-agdc-calls", __atomic_add_fetch(&calls, 1u, __ATOMIC_RELAXED), 32);
    if (cmd == 1) {
        if (!out || !outSize || *outSize != sizeof(nvga_agdc_vendor))
            return kIOReturnBadArgument;
        nvga_agdc_vendor *v = (nvga_agdc_vendor *) out;
        bzero(v, sizeof *v);
        v->version = 0x30000;
        strlcpy(v->vendor, "NVIDIA", sizeof v->vendor);
        v->vendor_id = 0x10de;
        v->vendor_class = 2;
        return kIOReturnSuccess;
    }
    if (cmd == 0x980) {   // one head: the framebuffer the display was armed with
        if (!out || !outSize || *outSize != sizeof(nvga_agdc_gpu))
            return kIOReturnBadArgument;
        nvga_agdc_gpu *g = (nvga_agdc_gpu *) out;
        bzero(g, sizeof *g);
        g->port_mask = 1u << 1;
        g->counts[0] = g->counts[1] = g->counts[2] = g->counts[3] = 1;
        g->max_framebuffers = 1;
        g->pci = pci;
        g->framebuffer[0] = fb;
        return kIOReturnSuccess;
    }
    const uint32_t n = __atomic_add_fetch(&refused, 1u, __ATOMIC_RELAXED);
    setProperty("nvga-agdc-last-refused", cmd, 32);
    if (n <= 20)
        IOLog("NVGA: AGDC command %#x (%lu bytes in) unsupported\n", cmd, inSize);
    return kIOReturnUnsupported;
}

// Once, for the life of the boot: the object keeps the framebuffer and the PCI device it reports.
void nvga_agdc_publish(IOService *framebuffer)
{
    static uint32_t once;
    IOService *p = framebuffer ? framebuffer->getProvider() : nullptr;
    while (p && !p->metaCast("IOPCIDevice"))
        p = p->getProvider();
    if (!p || __atomic_exchange_n(&once, 1u, __ATOMIC_ACQ_REL)) {
        IOLog("NVGA: AGDC not created (%s)\n", p ? "made already" : "no PCI device above the framebuffer");
        return;
    }
    NVGADeviceControl *d = OSTypeAlloc(NVGADeviceControl);
    if (!d || !d->init()) {
        IOLog("NVGA: AGDC not created (no memory)\n");
        OSSafeReleaseNULL(d);
        return;
    }
    framebuffer->retain();
    p->retain();
    d->fb = framebuffer;
    d->pci = p;
    if (!d->attach(p) || !d->start(p)) {
        IOLog("NVGA: AGDC did not start\n");
        d->detach(p);
        d->release();
        return;
    }
    IOLog("NVGA: AGDC up on %s (calls so far %u)\n", p->getName(), d->calls);
}
