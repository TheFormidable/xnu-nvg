// SPDX-License-Identifier: Apache-2.0
// NVGAccelerator, fases A2 y A3m: when NVGA may attach, and its start (docs/NVGA-A3m-metal.md). Mac SDK only (the
// host check compiles NVGAccelerator.cpp alone).
//
// NVGA matches the NVIDIA display function in the IOAccelerator match category (Info.plist), and probe() accepts it
// only if all of these hold, so that on the normal boot and on any boot without NVGRM it never attaches:
//   1. boot-args nvga=1 and nvgaccel=1 (opt-in; the K1 USB entry adds it, the internal disk never does). The kext itself sits in the
//      auxiliary KC, which every boot sees (Info.plist.in), so this gate is what keeps the normal boot unaffected;
//   2. the running build is the one the family layer was generated for (kern.osversion == NVGA_IOFAM_BUILD): the
//      vtable table is per build, and a different build must regenerate it (tools/iofam_contract.py) first;
//   3. XnuNvgRM (NVGRM, K1) is attached to the same PCI function.
// A3m's start() then opens NVGA's own RM client on NVGRM (as NVGAControl does, validated on the card in the 11th K1
// boot) and starts the family headless. MetalPluginName is NOT published at start: with no NVIDIA display head and no
// other GPU (K1 on this machine), the fork found that WindowServer, asking the plugin for its device at its own start,
// aborted ("Failed to create MetalDevice") and kept restarting. Root arms it after login (`nvga_ctl metal on`), and
// only processes started after that see the Metal device.
#include "NVGAccelerator.h"
#include <IOKit/IOLib.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IORangeAllocator.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <kern/clock.h>
#include <kern/task.h>
#include <kern/thread_call.h>
#include <libkern/c++/OSBoolean.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSNumber.h>
#include <sys/sysctl.h>
#include <string.h>

extern "C" {
#include "nvga_rm.h"
}

#pragma clang diagnostic ignored "-Wdeprecated-declarations"   // IOPCIDevice accessors, as NVGRM uses them

extern "C" boolean_t PE_parse_boot_argn(const char *arg_string, void *arg_ptr, int max_arg);

static bool nvga_build_matches(char *seen, size_t len)
{
    size_t n = len;
    if (sysctlbyname("kern.osversion", seen, &n, nullptr, 0) != 0)
        return false;
    seen[len - 1] = 0;
    return strcmp(seen, NVGA_IOFAM_BUILD) == 0;
}

static IOService *nvga_rm_service(IOService *provider)
{
    IOService *found = nullptr;
    OSIterator *it = provider->getChildIterator(gIOServicePlane);
    if (!it)
        return nullptr;
    while (OSObject *o = it->getNextObject()) {
        IOService *s = OSDynamicCast(IOService, o);
        if (s && s->metaCast("XnuNvgRM") && !s->isInactive()) {
            found = s;
            break;
        }
    }
    it->release();
    return found;
}

IOService *NVGAccelerator::probe(IOService *provider, SInt32 *score)
{
    int on = 0;
    char build[32] = {0};
    if (!PE_parse_boot_argn("nvga", &on, sizeof(on)) || on != 1)
        return nullptr;
    // A3m: a second opt-in of its own, so that a K1 boot can carry NVGAControl (nvga=1) without the accelerator, whose
    // first boots may disturb WindowServer (docs/NVGA-A3m-metal.md §6)
    on = 0;
    if (!PE_parse_boot_argn("nvgaccel", &on, sizeof(on)) || on != 1)
        return nullptr;
    if (!nvga_build_matches(build, sizeof(build))) {
        IOLog("NVGA: macOS %s no es la build de la tabla (%s); regenerar la capa de la familia\n", build,
              NVGA_IOFAM_BUILD);
        return nullptr;
    }
    if (!nvga_rm_service(provider)) {
        IOLog("NVGA: XnuNvgRM no está sobre este dispositivo; NVGA no se adjunta\n");
        return nullptr;
    }
    return IOGraphicsAccelerator2::probe(provider, score);
}

// ---- A3m ----

#define NVGA_METAL_PLUGIN "../../../Library/GPUBundles/NVMTLDriver"   // the fork's plugin until NVGMetal (NVGA-0 §4.6)
#define NVGA_METAL_CLASS "NVMTLDevice"
#define NVGA_STAMP_BYTES 16384u

static NVGAccelerator *volatile g_accel;   // one GPU on this machine

NVGAccelerator *nvgak::accelerator() { return __atomic_load_n(&g_accel, __ATOMIC_ACQUIRE); }

// What nvga_rm needs from the kext. A3m does not use the core's page-on/off (no IOSurface planes through NVGA yet), so
// the system-memory copy refuses: it is never asked to do work it cannot do.
static uint32_t sys_copy(void *, uint64_t, uint64_t, volatile void *, uint64_t, int) { return 1; }
static void sys_log(void *, const char *what, uint64_t a, uint64_t b)
{
    IOLog("NVGA: %s 0x%llx 0x%llx\n", what, (unsigned long long) a, (unsigned long long) b);
}
static uint64_t sys_now(void *)
{
    uint64_t ns = 0;
    absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
    return ns;
}

uint64_t nvgak::stamp_memory(NVGAccelerator *a, unsigned int *count)
{
    if (!a->stamps) {
        IOBufferMemoryDescriptor *md = IOBufferMemoryDescriptor::inTaskWithOptions(
            kernel_task, kIODirectionInOut | kIOMemoryPhysicallyContiguous, NVGA_STAMP_BYTES, 4096);
        if (md && md->prepare() == kIOReturnSuccess) {
            bzero(md->getBytesNoCopy(), NVGA_STAMP_BYTES);
            a->stamp_base = (volatile uint32_t *) md->getBytesNoCopy();
            a->stamp_count = NVGA_STAMP_BYTES / 4;
            a->stamps = md;
        } else if (md) {
            md->release();
        }
    }
    if (count)
        *count = a->stamps ? a->stamp_count : 0;
    return (uint64_t) (uintptr_t) a->stamps;
}

// As the fork's NVAccel::newGPUTask: one set of 32 GPU address ranges (1 TiB each, the first MiB kept out), shared by
// every task. The family hands out addresses from them; in A3m none is ever mapped (commitIntoGPUPageTable refuses,
// and says so), because no family channel runs GPU work.
OSObject *nvgak::new_task(NVGAccelerator *a)
{
    for (unsigned i = 0; i < 32; i++)
        if (!a->ranges[i]) {
            IORangeAllocator *r = IORangeAllocator::withRange(1ULL << 40, 4096);
            if (r)
                r->allocateRange(0, 0x100000);
            a->ranges[i] = r;
        }
    NVGATask *t = OSTypeAlloc(NVGATask);
    if (t && !t->init(a, 1, (IORangeAllocator **) a->ranges)) {
        t->release();
        t = nullptr;
    }
    return t;
}

// "nvga-slots": {slot name: calls}, refreshed every 2 s while the total changes
static void nvga_publish(thread_call_param_t p0, thread_call_param_t)
{
    NVGAccelerator *a = (NVGAccelerator *) p0;
    uint64_t total = 0;
    for (nvga_slot_stat *s = __atomic_load_n(&nvgak::slot_list, __ATOMIC_ACQUIRE); s; s = s->next)
        total += __atomic_load_n(&s->hits, __ATOMIC_RELAXED);
    if (total != a->published_hits) {
        if (OSDictionary *d = OSDictionary::withCapacity(48)) {
            for (nvga_slot_stat *s = __atomic_load_n(&nvgak::slot_list, __ATOMIC_ACQUIRE); s; s = s->next)
                if (OSNumber *n = OSNumber::withNumber(__atomic_load_n(&s->hits, __ATOMIC_RELAXED), 64)) {
                    d->setObject(s->name, n);
                    n->release();
                }
            a->setProperty("nvga-slots", d);
            d->release();
        }
        a->published_hits = total;
    }
    uint64_t when = 0;
    clock_interval_to_deadline(2, kSecondScale, &when);
    thread_call_enter_delayed((thread_call_t) a->publisher, when);
}

bool NVGAccelerator::start(IOService *provider)
{
    rm = nullptr;
    rm_status = 0;
    stamps = nullptr;
    stamp_base = nullptr;
    stamp_count = 0;
    for (unsigned i = 0; i < 32; i++)
        ranges[i] = nullptr;
    publisher = nullptr;
    published_hits = 0;
    metal_armed = false;

    IOPCIDevice *pci = OSDynamicCast(IOPCIDevice, provider);
    IOService *xr = nvga_rm_service(provider);
    if (!pci || !xr) {
        IOLog("NVGA: A3m: %s\n", pci ? "XnuNvgRM ya no está" : "el proveedor no es un IOPCIDevice");
        return false;
    }
    struct nvg_rm_ptrs ptrs;
    bzero(&ptrs, sizeof(ptrs));
    ptrs.abi = NVG_RM_PTRS_ABI;
    ptrs.size = sizeof(ptrs);
    IOReturn r = xr->callPlatformFunction(NVG_RM_PTRS_FUNCTION, false, &ptrs, nullptr, nullptr, nullptr);
    if (r != kIOReturnSuccess) {
        IOLog("NVGA: A3m: nvgRmPointers 0x%x (abi %u)\n", r, ptrs.abi);
        return false;
    }
    rm = (struct nvga_rm *) IOMalloc(sizeof(*rm));
    if (!rm)
        return false;
    bzero(rm, sizeof(*rm));
    struct nvga_rm_sys sys = { nullptr, sys_copy, sys_log, sys_now };
    rm_status = nvga_rm_open(rm, &ptrs, 0, pci->getBusNumber(), pci->getDeviceNumber(), pci->getFunctionNumber(), &sys);
    // the A3a lesson: state that a K1 boot can read without the kernel log
    setProperty("nvga-rm-open-status", rm_status, 32);
    if (rm_status != 0) {
        IOLog("NVGA: A3m: el RM no abrió (0x%x); el acelerador no arranca\n", rm_status);
        setProperty("nvga-state", "rm-open-failed");
        IOFree(rm, sizeof(*rm));
        rm = nullptr;
        return false;
    }
    setProperty("nvga-gpu-id", rm->gpu_id, 32);
    setProperty("nvga-state", "starting-family");
    __atomic_store_n(&g_accel, this, __ATOMIC_RELEASE);
    if (!IOGraphicsAccelerator2::start(provider)) {
        IOLog("NVGA: A3m: IOGraphicsAccelerator2::start falló\n");
        setProperty("nvga-state", "family-start-failed");
        __atomic_store_n(&g_accel, (NVGAccelerator *) nullptr, __ATOMIC_RELEASE);
        nvga_rm_close(rm);
        IOFree(rm, sizeof(*rm));
        rm = nullptr;
        return false;
    }
    // what programs that walk IOAccelerator services read (as the fork publishes them); no MetalPluginName yet (above)
    if (!getProperty("IOAccelRevision"))
        setProperty("IOAccelRevision", 2ULL, 32);
    if (!getProperty("IOVARendererID"))
        setProperty("IOVARendererID", 0x01020000ULL, 32);
    setProperty("NVAccelPrimary", kOSBooleanTrue);
    setProperty("NVAccelHeadless", kOSBooleanTrue);
    setProperty("nvga-phase", "A3m");
    setProperty("nvga-metal", kOSBooleanFalse);
    setProperty("nvga-state", "started");
    publisher = thread_call_allocate(nvga_publish, this);
    if (publisher)
        nvga_publish(this, nullptr);
    IOLog("NVGA: A3m: acelerador arrancado sin pantalla sobre NVGRM (gpu 0x%x, cliente 0x%x); Metal sin armar\n",
          rm->gpu_id, rm->h_client);
    registerService();
    return true;
}

// Root only: {"nvga-metal": true} publishes MetalPluginName (processes started afterwards get the Metal device);
// false withdraws it. Everything else goes to the family.
IOReturn NVGAccelerator::setProperties(OSObject *properties)
{
    OSDictionary *d = OSDynamicCast(OSDictionary, properties);
    OSBoolean *arm = d ? OSDynamicCast(OSBoolean, d->getObject("nvga-metal")) : nullptr;
    if (!arm)
        return IOGraphicsAccelerator2::setProperties(properties);
    if (IOUserClient::clientHasPrivilege(current_task(), kIOClientPrivilegeAdministrator) != kIOReturnSuccess)
        return kIOReturnNotPrivileged;
    if (arm->isTrue()) {
        setProperty("MetalPluginName", NVGA_METAL_PLUGIN);
        setProperty("MetalPluginClassName", NVGA_METAL_CLASS);
    } else {
        removeProperty("MetalPluginName");
        removeProperty("MetalPluginClassName");
    }
    metal_armed = arm->isTrue();
    setProperty("nvga-metal", arm);
    IOLog("NVGA: A3m: Metal %s\n", metal_armed ? "armado (procesos nuevos)" : "desarmado");
    return kIOReturnSuccess;
}

void NVGAccelerator::stop(IOService *provider)
{
    if (publisher) {
        thread_call_cancel_wait((thread_call_t) publisher);
        thread_call_free((thread_call_t) publisher);
        publisher = nullptr;
    }
    IOGraphicsAccelerator2::stop(provider);
    __atomic_store_n(&g_accel, (NVGAccelerator *) nullptr, __ATOMIC_RELEASE);
    for (unsigned i = 0; i < 32; i++)
        if (ranges[i]) {
            ((IORangeAllocator *) ranges[i])->release();
            ranges[i] = nullptr;
        }
    if (stamps) {
        ((IOBufferMemoryDescriptor *) stamps)->complete();
        ((IOBufferMemoryDescriptor *) stamps)->release();
        stamps = nullptr;
        stamp_base = nullptr;
    }
    if (rm) {
        nvga_rm_close(rm);
        IOFree(rm, sizeof(*rm));
        rm = nullptr;
    }
}
