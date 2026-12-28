// SPDX-License-Identifier: GPL-3.0-only
// NVGA 0.6.18: the AppleGraphicsDeviceControl (AGDC) object of the NVIDIA GPU.
//
// CoreDisplay maps each IOFramebuffer to a display pipe from the map IOPresentment builds, and IOPresentment builds it
// by asking the GPU's AGDC object for its vendor and its framebuffers. Without one it logs "Unable to get AGDC
// information" and CoreDisplay "Unable to find display pipe for IOFB service": frames then take the legacy surface path
// and the pipe only sees gamma transactions (K1 12-11, black screen). The reference driver solves it the same way
// (kexts/NVRMAGDC); no code is copied.
//
// The class below is Apple's as this macOS has it (24H241 SystemKC): 0x110 bytes; after IOService's slots, a pure
// vendor_doDeviceAttribute, the overload that forwards to it, and eight reserved ones.
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOLib.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <IOKit/graphics/IOFramebuffer.h>
#include "nvga_agdc.h"
#include "nvga_gamma_core.h"   // 0.6.46: the AGDC gamma entry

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
struct nvga_agdc_timing {          // 0x94 bytes
    uint32_t insets_and_signal[7];
    uint64_t pixel_clock, min_pixel_clock, max_pixel_clock;   // Hz
    uint32_t h_active, h_blank, h_sync_offset, h_sync_width;
    uint32_t v_active, v_blank, v_sync_offset, v_sync_width;
    uint32_t borders[4];
    uint32_t h_sync_config, h_sync_level, v_sync_config, v_sync_level;
    uint32_t links, v_blank_extension;
    uint16_t pixel_encoding, bits_per_component, colorimetry, dynamic_range;
    uint16_t dsc[4];
    uint8_t  reserved[8];
};
struct nvga_agdc_link {            // command 0x921: in with the framebuffer's index, out filled
    int32_t  id;
    int32_t  group;
    uint64_t flags;
    nvga_agdc_timing timing;
    uint32_t port, stream, state;
};
struct nvga_agdc_caps {            // command 0x711: in with index, capability type and room for 8 entries
    uint32_t index, type, count;
    uint8_t  entry[8][0x32c];
};
#pragma pack(pop)
static_assert(sizeof(nvga_agdc_timing) == 0x94, "AGDC timing is 0x94 bytes");
static_assert(sizeof(nvga_agdc_link) == 0xb0, "AGDC link config is 0xb0 bytes");
static_assert(sizeof(nvga_agdc_caps) == 0x196c, "AGDC extended capability is 0x196c bytes");
static_assert(sizeof(((nvga_agdc_caps *) nullptr)->entry[0]) == NVGA_AGDC_ENTRY_BYTES, "AGDC capability entry");
#define NVGA_AGDC_CAP_PLANE_SCALER 0x10u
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
    bool timing(IODetailedTimingInformationV2 *t);
};
OSDefineMetaClassAndStructors(NVGADeviceControl, AppleGraphicsDeviceControl)

// The framebuffer's current timing (its startup one before the first mode set), through IOFramebuffer's own calls.
bool NVGADeviceControl::timing(IODetailedTimingInformationV2 *t)
{
    IOFramebuffer *f = fb && fb->metaCast("IOFramebuffer") ? static_cast<IOFramebuffer *>(fb) : nullptr;
    IODisplayModeID mode = 0;
    IOIndex depth = 0;
    if (!f || (f->getCurrentDisplayMode(&mode, &depth) != kIOReturnSuccess &&
               f->getStartupDisplayMode(&mode, &depth) != kIOReturnSuccess))
        return false;
    IOTimingInformation info;
    bzero(&info, sizeof info);
    if (f->getTimingInfoForDisplayMode(mode, &info) != kIOReturnSuccess || !(info.flags & kIODetailedTimingValid))
        return false;
    *t = info.detailedInfo.v2;
    return t->horizontalActive && t->verticalActive && t->pixelClock;
}

IOReturn NVGADeviceControl::vendor_doDeviceAttribute(unsigned int cmd, unsigned long *in, unsigned long inSize,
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
    // IOPresentment reads the display's capabilities with these two; it gives up on the pipe without either (0x80e,
    // 0x2006). Of 0x711 NVGA answers the plane scaler and (0.6.46) gamma; any other type may be refused: it then leaves that feature out.
    if (cmd == 0x921) {
        if (!in || !out || !outSize || inSize != sizeof(nvga_agdc_link) || *outSize != sizeof(nvga_agdc_link))
            return kIOReturnBadArgument;
        const int32_t id = ((const nvga_agdc_link *) in)->id;
        IODetailedTimingInformationV2 t;
        if (id != 0 || !timing(&t)) {
            IOLog("NVGA: AGDC link config of framebuffer %d not answered\n", id);
            return kIOReturnNotFound;
        }
        nvga_agdc_link *l = (nvga_agdc_link *) out;
        bzero(l, sizeof *l);
        l->id = id;
        l->group = -1;
        l->flags = 0x1 | 0x2 | 0x8;   // bit 0: IOPresentment goes on to ask for the link's capabilities
        l->timing.pixel_clock = l->timing.min_pixel_clock = l->timing.max_pixel_clock = t.pixelClock;
        l->timing.h_active = t.horizontalActive;
        l->timing.h_blank = t.horizontalBlanking;
        l->timing.h_sync_offset = t.horizontalSyncOffset;
        l->timing.h_sync_width = t.horizontalSyncPulseWidth;
        l->timing.v_active = t.verticalActive;
        l->timing.v_blank = t.verticalBlanking;
        l->timing.v_sync_offset = t.verticalSyncOffset;
        l->timing.v_sync_width = t.verticalSyncPulseWidth;
        l->timing.h_sync_config = t.horizontalSyncConfig ? 1 : 0;
        l->timing.v_sync_config = t.verticalSyncConfig ? 1 : 0;
        l->timing.links = 1;
        l->timing.pixel_encoding = 1;       // RGB 4:4:4
        l->timing.bits_per_component = 2;   // 8
        l->timing.colorimetry = 1;
        l->timing.dynamic_range = 1;
        l->port = 1;
        l->state = 1;
        return kIOReturnSuccess;
    }
    if (cmd == 0x711 && in && out && outSize && inSize == sizeof(nvga_agdc_caps) && *outSize == sizeof(nvga_agdc_caps) &&
        ((const nvga_agdc_caps *) in)->type == NVGA_AGDC_CAP_PLANE_SCALER) {
        const uint32_t index = ((const nvga_agdc_caps *) in)->index;
        IODetailedTimingInformationV2 t;
        if (index != 0 || !timing(&t))
            return kIOReturnNotFound;
        nvga_agdc_caps *c = (nvga_agdc_caps *) out;   // may be the input buffer: read above, cleared here
        bzero(c, sizeof *c);
        c->index = index;
        c->type = NVGA_AGDC_CAP_PLANE_SCALER;
        c->count = 1;   // one plane, no scaling: source and destination are the mode's size
        const uint32_t w = t.horizontalActive, h = t.verticalActive, formats = 0x70007;
        const struct { uint16_t at; uint32_t v; } f[] = {
            { 0x000, 0x80004 }, { 0x01c, 1 }, { 0x024, h }, { 0x028, w }, { 0x02c, h }, { 0x030, w }, { 0x034, formats },
            { 0x1a4, 1 }, { 0x1ac, h }, { 0x1b0, w }, { 0x1b4, h }, { 0x1b8, w }, { 0x1bc, formats },
        };
        for (unsigned i = 0; i < sizeof f / sizeof f[0]; i++)
            memcpy(&c->entry[0][f[i].at], &f[i].v, sizeof f[i].v);
        return kIOReturnSuccess;
    }
    // 0.6.46: gamma (type 2). Without it IOPresentment gives plane 0 no gamma, CoreDisplay logs "plane with no gamma" and,
    // on NVIDIA, sends no LUT at all (it takes gamma from IOPresentment there, not IOFramebuffer: K1 17-dic, gamma-commits
    // 0). One 16-bit entry of 1024 values for plane 0; the table arrives as the pipe's post-gamma (nvga_present.cpp).
    if (cmd == 0x711 && in && out && outSize && inSize == sizeof(nvga_agdc_caps) && *outSize == sizeof(nvga_agdc_caps) &&
        ((const nvga_agdc_caps *) in)->type == NVGA_AGDC_CAP_GAMMA) {
        const uint32_t index = ((const nvga_agdc_caps *) in)->index;
        if (index != 0)
            return kIOReturnNotFound;
        nvga_agdc_caps *c = (nvga_agdc_caps *) out;
        bzero(c, sizeof *c);
        c->index = index;
        c->type = NVGA_AGDC_CAP_GAMMA;
        c->count = 1;
        nvga_gamma_agdc_entry(c->entry[0]);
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
