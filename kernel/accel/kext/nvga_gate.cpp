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
// A3m's start() then checks NVGRM's table (nvgRmPointers) and starts the family headless; it opens no RM client (a GPU
// open at boot would come before the K1 ladder): A4 opens NVGA's own on the first use of its user client. MetalPluginName is NOT published at start: with no NVIDIA display head and no
// other GPU (K1 on this machine), the fork found that WindowServer, asking the plugin for its device at its own start,
// aborted ("Failed to create MetalDevice") and kept restarting. Root arms it after login (`nvga_ctl metal on`), and
// only processes started after that see the Metal device.
#include "NVGAccelerator.h"
#include "nvga_selstat.h"
#include <IOKit/IOLib.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IORangeAllocator.h>
#include <IOKit/IOTimerEventSource.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <kern/clock.h>
#include <kern/task.h>
#include <libkern/c++/OSBoolean.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSNumber.h>
#include <sys/proc.h>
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

// A4, "nvga-selectors" (nvga_selstat.h): every call of the user clients NVGA subclasses, and every open, by process.
// Static (zero-filled, 256 records) so that it never needs an allocation or a lock on the caller's path, and lives as
// long as the kext: a user client can still be closing after stop().
static struct nvga_selstat g_selstat;

void nvgak::count_call(unsigned kind, uint32_t selector, IOReturn rc)
{
    char name[NVGA_SELSTAT_NAME];
    bzero(name, sizeof(name));
    proc_selfname(name, (int) sizeof(name));
    nvga_selstat_hit(&g_selstat, kind, selector, name, (uint32_t) rc);
}

// {"<process> <client> <selector>": {"calls": n, "<error code>": n, ..., "other-errors": n}}; the open of a client
// is "<process> open type <t>". Plus nvga-selectors-total and nvga-selectors-dropped (no free record).
static void nvga_publish_selectors(NVGAccelerator *a, uint64_t total)
{
    OSDictionary *d = OSDictionary::withCapacity(64);
    if (!d)
        return;
    for (unsigned i = 0; i < NVGA_SELSTAT_SLOTS; i++) {
        struct nvga_selstat_rec *r = &g_selstat.rec[i];
        uint64_t key = __atomic_load_n(&r->key, __ATOMIC_ACQUIRE);
        if (!key || !__atomic_load_n(&r->ready, __ATOMIC_ACQUIRE))
            continue;
        OSDictionary *e = OSDictionary::withCapacity(2 + NVGA_SELSTAT_RCS);
        if (!e)
            break;
        char k[64];
        unsigned kind = nvga_selstat_kind(key);
        uint32_t sel = nvga_selstat_selector(key);
        if (kind == NVGA_UC_NVGA && (sel & NVGA_SELSTAT_OPEN))   // an open of NVGA's own client: its full type
            snprintf(k, sizeof(k), "%s open type 0x4e47%04x", r->name, sel & 0xffffu);
        else
            snprintf(k, sizeof(k), "%s %s%s %u", r->name, nvga_selstat_kind_name(kind), kind == NVGA_UC_OPEN ? " type" : "",
                     sel);
        if (OSNumber *n = OSNumber::withNumber(__atomic_load_n(&r->calls, __ATOMIC_RELAXED), 64)) {
            e->setObject("calls", n);
            n->release();
        }
        for (unsigned j = 0; j < NVGA_SELSTAT_RCS; j++) {
            uint32_t code = __atomic_load_n(&r->rc_code[j], __ATOMIC_ACQUIRE);
            if (!code)
                continue;
            char c[16];
            snprintf(c, sizeof(c), "0x%08x", code);
            if (OSNumber *n = OSNumber::withNumber(__atomic_load_n(&r->rc_n[j], __ATOMIC_RELAXED), 64)) {
                e->setObject(c, n);
                n->release();
            }
        }
        if (uint64_t other = __atomic_load_n(&r->rc_other, __ATOMIC_RELAXED))
            if (OSNumber *n = OSNumber::withNumber(other, 64)) {
                e->setObject("other-errors", n);
                n->release();
            }
        d->setObject(k, e);
        e->release();
    }
    a->setProperty("nvga-selectors", d);
    d->release();
    a->setProperty("nvga-selectors-total", total, 64);
    a->setProperty("nvga-selectors-dropped", __atomic_load_n(&g_selstat.dropped, __ATOMIC_RELAXED), 64);
}

// "nvga-slots": {slot name: calls}, refreshed every 2 s while the total changes, from a timer on NVGA's own work loop
// (not the family's). IOTimerEventSource, because thread_call_cancel_wait, the safe way to stop a thread call, is a
// private kernel symbol that kmutil refuses to link (13th K1 preparation, 2026-12-04).
static void nvga_publish(OSObject *owner, IOTimerEventSource *timer)
{
    NVGAccelerator *a = OSDynamicCast(NVGAccelerator, owner);
    if (!a)
        return;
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
    uint64_t calls = __atomic_load_n(&g_selstat.total, __ATOMIC_RELAXED);
    if (calls != a->published_calls) {
        nvga_publish_selectors(a, calls);
        a->published_calls = calls;
    }
    if (timer)
        timer->setTimeoutMS(2000);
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
    publisher_loop = nullptr;
    published_hits = 0;
    published_calls = 0;
    a4 = nullptr;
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
    // A3m opens no RM client: none of its slots uses one (no VRAM through the family, §4), and opening the GPU here, at
    // boot, would put a GPU open ahead of the K1 ladder (whose L2 is exactly that) and of every test of the boot. The RM
    // is opened when a slot first needs it (VRAM resources, D-A12's copy channel), as NVGAControl does on its first
    // SELFTEST. Here only the table is checked: NVGRM answers and is the version the backend was written for.
    // A4: NVGA's RM client opens on the first use of NVGA's own user client (nvga_surf.cpp), not here
    if (!nvgak::a4_init(this, &ptrs, pci->getBusNumber(), pci->getDeviceNumber(), pci->getFunctionNumber())) {
        IOLog("NVGA: A4: sin memoria para el estado de superficies\n");
        return false;
    }
    setProperty("nvga-rm-version", ptrs.version ? ptrs.version : "?");
    setProperty("nvga-rm", "ptrs-ok, sin abrir (se abre con el primer cliente de NVGA)");
    setProperty("nvga-state", "starting-family");
    __atomic_store_n(&g_accel, this, __ATOMIC_RELEASE);
    if (!IOGraphicsAccelerator2::start(provider)) {
        IOLog("NVGA: A3m: IOGraphicsAccelerator2::start falló\n");
        setProperty("nvga-state", "family-start-failed");
        __atomic_store_n(&g_accel, (NVGAccelerator *) nullptr, __ATOMIC_RELEASE);
        nvgak::a4_stop(this);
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
    if (IOWorkLoop *wl = IOWorkLoop::workLoop()) {
        IOTimerEventSource *t = IOTimerEventSource::timerEventSource(this, nvga_publish);
        if (t && wl->addEventSource(t) == kIOReturnSuccess) {
            publisher_loop = wl;
            publisher = t;
            t->setTimeoutMS(10);
        } else {
            if (t)
                t->release();
            wl->release();
        }
    }
    IOLog("NVGA: A3m: acelerador arrancado sin pantalla sobre NVGRM %s; Metal sin armar\n",
          ptrs.version ? ptrs.version : "?");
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
    if (publisher) {   // removeEventSource takes the work loop's gate: no timeout runs after it returns
        IOTimerEventSource *t = (IOTimerEventSource *) publisher;
        t->cancelTimeout();
        ((IOWorkLoop *) publisher_loop)->removeEventSource(t);
        t->release();
        ((IOWorkLoop *) publisher_loop)->release();
        publisher = nullptr;
        publisher_loop = nullptr;
    }
    nvgak::a4_stop(this);   // under the family's lock, which the family's stop may take down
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
