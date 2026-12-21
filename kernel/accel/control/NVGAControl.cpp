// SPDX-License-Identifier: Apache-2.0
// NVGA fase A3a: NVGAControl and its user client. See NVGAControl.h and nvga_selftest.h.
#include "NVGAControl.h"
#include <IOKit/IOLib.h>
#include <IOKit/pci/IOPCIDevice.h>
#include <kern/clock.h>
#include <kern/sched_prim.h>
#include <string.h>

extern "C" {
#include "nvga_abi.h"
#include "nvga_core.h"
#include "nvga_selftest.h"
}

#pragma clang diagnostic ignored "-Wdeprecated-declarations"   // IOPCIDevice accessors, as NVGRM uses them

extern "C" boolean_t PE_parse_boot_argn(const char *arg_string, void *arg_ptr, int max_arg);

OSDefineMetaClassAndStructors(NVGAControl, IOService)
OSDefineMetaClassAndStructors(NVGAControlUserClient, IOUserClient)

#define NVGA_CTL_PLANES 16u
#define NVGA_CTL_BUDGET (512ull << 20)   // what the control service lets the core hold in video memory

// ---- what the RM backend needs from IOKit: the plane's system memory, the log, the clock ----

static uint32_t sys_copy(void *ctx, uint64_t cookie, uint64_t off, volatile void *va, uint64_t bytes, int to_vram)
{
    (void) ctx;
    IOMemoryDescriptor *md = (IOMemoryDescriptor *) (uintptr_t) cookie;
    if (!md || off + bytes > md->getLength())
        return 1;
    // va is a write-combined BAR1 kernel mapping (A3), or NVGA's cached, GPU-snooped staging in system memory (the copy
    // engine, A4): plain stores and loads either way, no cache maintenance needed
    IOByteCount n = to_vram ? md->readBytes(off, (void *) va, bytes) : md->writeBytes(off, (const void *) va, bytes);
    return n == bytes ? 0 : 1;
}

static void sys_log(void *ctx, const char *what, uint64_t a, uint64_t b)
{
    (void) ctx;
    IOLog("NVGA: %s 0x%llx 0x%llx\n", what, (unsigned long long) a, (unsigned long long) b);
}

static uint64_t sys_now(void *ctx)
{
    (void) ctx;
    uint64_t ns = 0;
    absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
    return ns;
}

static uint64_t now_ns(void) { return sys_now(nullptr); }

// A4 (D-A12): the copy engine's and the holds' waits. wake runs in the RM's notification context (the semaphore
// surface's waiter callback): thread_wakeup only. sleep: asserting the wait first and then looking at gen loses no
// wakeup; when gen already moved, the thread wakes its own wait and thread_block returns at once.
static void sys_wake(void *ctx, volatile uint32_t *gen)
{
    (void) ctx;
    thread_wakeup_prim((event_t) gen, FALSE, THREAD_AWAKENED);
}

static void sys_sleep(void *ctx, volatile uint32_t *gen, uint32_t seen, uint64_t ns)
{
    (void) ctx;
    if (*gen != seen)
        return;
    uint64_t us = ns / 1000;
    assert_wait_timeout((event_t) gen, THREAD_UNINT, (uint32_t) (us ? (us < 0xffffffffull ? us : 0xffffffffull) : 1),
                        NSEC_PER_USEC);
    if (*gen != seen)
        thread_wakeup_prim((event_t) gen, FALSE, THREAD_AWAKENED);
    thread_block(THREAD_CONTINUE_NULL);
}

// ---- the service ----

IOService *NVGAControl::probe(IOService *provider, SInt32 *score)
{
    int on = 0, lvl = 0;   // K1 mode (xnvg>=1) is enough; nvga=0 is the emergency switch
    const bool given = PE_parse_boot_argn("nvga", &on, sizeof(on));
    if (given ? on != 1 : !(PE_parse_boot_argn("xnvg", &lvl, sizeof(lvl)) && lvl >= 1))
        return nullptr;
    if (!provider->metaCast("XnuNvgRM") || provider->isInactive())
        return nullptr;
    return IOService::probe(provider, score);
}

bool NVGAControl::start(IOService *provider)
{
    if (!IOService::start(provider))
        return false;
    lock = IOLockAlloc();
    rm = (struct nvga_rm *) IOMalloc(sizeof(*rm));
    core = (struct nvga *) IOMalloc(sizeof(*core));
    planes = (struct nvga_plane *) IOMalloc(sizeof(*planes) * NVGA_CTL_PLANES);
    if (rm)
        bzero(rm, sizeof(*rm));
    if (core)
        bzero(core, sizeof(*core));
    if (planes)
        bzero(planes, sizeof(*planes) * NVGA_CTL_PLANES);
    IOPCIDevice *pci = OSDynamicCast(IOPCIDevice, provider->getProvider());
    if (!lock || !rm || !core || !planes || !pci) {
        IOLog("NVGA: control: %s\n", pci ? "sin memoria" : "XnuNvgRM no está sobre un IOPCIDevice");
        stop(provider);
        return false;
    }
    pci_vendor = pci->configRead16(kIOPCIConfigVendorID);
    pci_device = pci->configRead16(kIOPCIConfigDeviceID);

    bzero(&ptrs, sizeof(ptrs));
    ptrs.abi = NVG_RM_PTRS_ABI;
    ptrs.size = sizeof(ptrs);
    IOReturn r = provider->callPlatformFunction(NVG_RM_PTRS_FUNCTION, false, &ptrs, nullptr, nullptr, nullptr);
    if (r != kIOReturnSuccess) {
        IOLog("NVGA: control: nvgRmPointers 0x%x (abi %u)\n", r, ptrs.abi);
        stop(provider);
        return false;
    }
#ifndef NVGA_RM_VERSION
#error NVGA_RM_VERSION must be set from the selected OGKM version by build_kext.sh
#endif
    if (!ptrs.version || strcmp(ptrs.version, NVGA_RM_VERSION) != 0) {
        IOLog("NVGA: control: RM NVIDIA %s, control built for %s; refusing to attach\n",
              ptrs.version ? ptrs.version : "(null)", NVGA_RM_VERSION);
        stop(provider);
        return false;
    }
    pci_bus = pci->getBusNumber();
    pci_slot = pci->getDeviceNumber();
    pci_function = pci->getFunctionNumber();
    IOLog("NVGA: control (A3a) sobre XnuNvgRM en %02x:%02x.%x %04x:%04x, RM %s; la GPU se abre en el primer SELFTEST\n",
          pci_bus, pci_slot, pci_function, pci_vendor, pci_device, ptrs.version ? ptrs.version : "?");
    // State readable without root or the kernel log (ioreg -r -c NVGAControl): the K1 boots read it remotely
    setProperty("nvga-state", "ptrs-ok");
    setProperty("nvga-rm-version", ptrs.version ? ptrs.version : "?");
    registerService();
    return true;
}

// Under lock. NVGA's RM side: version check, GPU open (a reference, like a /dev/nvidiaN open), client, device,
// subdevice. Its status is what SELFTEST reports.
void NVGAControl::openRM(void)
{
    if (rm_open)
        return;
    struct nvga_rm_sys sys = { nullptr, sys_copy, sys_log, sys_now, sys_wake, sys_sleep, nullptr, nullptr, nullptr, nullptr, nullptr };
    open_status = nvga_rm_open(rm, &ptrs, 0, pci_bus, pci_slot, pci_function, &sys);
    rm_open = open_status == 0;
    if (rm_open) {
        nvga_rm_backend(rm, &be);
        nvga_init(core, &be, planes, NVGA_CTL_PLANES, NVGA_CTL_BUDGET);
    }
    IOLog("NVGA: control: RM %s (0x%x), gpu 0x%x, cliente 0x%x\n", rm_open ? "abierto" : "no abierto", open_status,
          rm->gpu_id, rm->h_client);
    setProperty("nvga-state", rm_open ? "rm-open" : "rm-open-failed");
    setProperty("nvga-rm-open-status", open_status, 32);
    setProperty("nvga-gpu-id", rm->gpu_id, 32);
    setProperty("nvga-sem-stride", rm->sem_stride, 32);
}

void NVGAControl::stop(IOService *provider)
{
    if (lock) {
        IOLockLock(lock);
        if (core && rm_open) {
            if (st_sys)
                nvga_plane_remove(core, NVGA_SELFTEST_SURFACE, 0);
            for (uint32_t i = 0; i < NVGA_CTL_PLANES; i++)
                if (planes[i].surface)
                    nvga_plane_remove(core, planes[i].surface, planes[i].plane);
        }
        if (rm && rm_open)
            nvga_rm_close(rm);
        rm_open = false;
        IOLockUnlock(lock);
    }
    OSSafeReleaseNULL(st_sys);
    st_task = nullptr;
    IOService::stop(provider);
}

void NVGAControl::free()
{
    if (planes)
        IOFree(planes, sizeof(*planes) * NVGA_CTL_PLANES), planes = nullptr;
    if (core)
        IOFree(core, sizeof(*core)), core = nullptr;
    if (rm)
        IOFree(rm, sizeof(*rm)), rm = nullptr;
    if (lock)
        IOLockFree(lock), lock = nullptr;
    IOService::free();
}

IOReturn NVGAControl::newUserClient(task_t owningTask, void *securityID, UInt32 type, OSDictionary *properties,
                                    IOUserClient **handler)
{
    if (type != NVGA_UC_CONTROL)
        return kIOReturnBadArgument;
    // The test selectors allocate video memory and copy through BAR1: administrators only in A3a.
    if (IOUserClient::clientHasPrivilege(securityID, kIOClientPrivilegeAdministrator) != kIOReturnSuccess)
        return kIOReturnNotPrivileged;
    NVGAControlUserClient *uc = OSTypeAlloc(NVGAControlUserClient);
    if (!uc)
        return kIOReturnNoMemory;
    if (!uc->initWithTask(owningTask, securityID, type, properties) || !uc->attach(this) || !uc->start(this)) {
        uc->detach(this);
        uc->release();
        return kIOReturnError;
    }
    *handler = uc;
    return kIOReturnSuccess;
}

static uint32_t pattern(uint64_t i) { uint32_t x = (uint32_t) (i * 0x9e3779b1u) ^ 0x4e474131u; return x ^ (x >> 15); }

void NVGAControl::selftest(task_t task, struct nvga_selftest *t)
{
    uint64_t bytes = (uint64_t) t->mib << 20;
    openRM();
    t->open_status = open_status;
    t->gpu_id = rm->gpu_id;
    t->device_instance = rm->device_instance;
    t->h_client = rm->h_client;
    t->first_mismatch = ~0ull;
    if (!rm_open)
        return;
    if (st_sys) {                                 // one SELFTEST plane at a time: SELFTEST_END first
        t->alloc_status = NVGA_ST_BUSY;
        return;
    }
    IOBufferMemoryDescriptor *a = IOBufferMemoryDescriptor::withOptions(kIODirectionInOut, bytes, page_size);
    IOBufferMemoryDescriptor *b = IOBufferMemoryDescriptor::withOptions(kIODirectionInOut, bytes, page_size);
    if (!a || !b) {
        t->alloc_status = NVGA_ST_LIMIT;
        OSSafeReleaseNULL(a);
        OSSafeReleaseNULL(b);
        return;
    }
    uint32_t *pa = (uint32_t *) a->getBytesNoCopy(), *pb = (uint32_t *) b->getBytesNoCopy();
    for (uint64_t i = 0; i < bytes / 4; i++)
        pa[i] = pattern(i), pb[i] = ~pattern(i);

    // 2-3: the raw backend: alloc, page-on, page-off, compare, free
    uint32_t h = 0;
    uint64_t t0 = now_ns();
    t->alloc_status = be.vram_alloc(be.ctx, bytes, NVGA_LAYOUT_PITCH, &h, &t->granted_bytes);
    t->alloc_ns = now_ns() - t0;
    if (t->alloc_status == 0) {
        t0 = now_ns();
        t->pageon_status = be.copy(be.ctx, h, (uint64_t) (uintptr_t) a, bytes, 1);
        t->pageon_ns = now_ns() - t0;
        if (t->pageon_status == 0) {
            t0 = now_ns();
            t->pageoff_status = be.copy(be.ctx, h, (uint64_t) (uintptr_t) b, bytes, 0);
            t->pageoff_ns = now_ns() - t0;
        }
        if (t->pageon_status == 0 && t->pageoff_status == 0) {
            t->compare_ok = 1;
            for (uint64_t i = 0; i < bytes / 4; i++)
                if (pa[i] != pb[i]) {
                    t->compare_ok = 0;
                    t->first_mismatch = i * 4;
                    break;
                }
        }
        be.vram_free(be.ctx, h);
        t->free_status = rm->last_status;
    }
    b->release();

    // 4-5: the grant through the core, on a plane backed by the pattern buffer
    if (t->client) {
        struct nvga_plane_desc d;
        bzero(&d, sizeof(d));
        d.width = 1024;
        d.bytes_per_row = 4096;
        d.height = (uint32_t) (bytes / 4096);
        d.format = 0x42475241;   // 'BGRA'
        d.bytes = bytes;
        d.layout = NVGA_LAYOUT_PITCH;
        uint32_t st = nvga_plane_add(core, NVGA_SELFTEST_SURFACE, 0, (uint64_t) (uintptr_t) task, &d,
                                     (uint64_t) (uintptr_t) a);
        if (st != NVGA_ST_OK) {
            t->grant_status = st;
        } else {
            st_sys = a, a = nullptr;
            st_task = task;
            struct nvga_surf_share r;
            bzero(&r, sizeof(r));
            r.version = NVGA_SURF_SHARE_VERSION;
            r.surface = NVGA_SELFTEST_SURFACE;
            r.client = t->client;
            r.size = bytes;
            t0 = now_ns();
            nvga_grant(core, (uint64_t) (uintptr_t) task, 1, &r);
            t->grant_ns = now_ns() - t0;
            t->grant_status = r.status;
            t->source_client = r.source_client;
            t->source_memory = r.source_memory;
            t->block = r.block;
            struct nvga_surf_share n = r;
            n.client = t->client + 1;
            n.status = 0;
            n.source_client = n.source_memory = 0;
            nvga_grant(core, (uint64_t) (uintptr_t) task, 1, &n);
            t->refuse_status = n.status;
        }
    }
    OSSafeReleaseNULL(a);
}

// A4: the copy engine against BAR1 (nvga_selftest.h, SELFTEST_CE). Under lock.
static int same(const uint32_t *a, const uint32_t *b, uint64_t words, uint64_t *first)
{
    for (uint64_t i = 0; i < words; i++)
        if (a[i] != b[i]) {
            if (*first == ~0ull)
                *first = i * 4;
            return 0;
        }
    return 1;
}

void NVGAControl::selftestCE(struct nvga_selftest_ce *t)
{
    const uint64_t bytes = (uint64_t) t->mib << 20;
    openRM();
    t->open_status = open_status;
    t->first_mismatch = ~0ull;
    if (!rm_open)
        return;
    t->ce_status = nvga_ce_start(rm);
    t->state = rm->ce.state;
    t->init_step = rm->ce.init_step;
    t->init_status = rm->ce.init_status;
    t->bound = rm->ce.bound;
    t->host_class = rm->ce.host_class;
    t->ce_class = rm->ce.ce_class;
    t->engine = rm->ce.engine;
    t->class_engine_id = rm->ce.class_engine_id;
    t->stage_bytes = rm->ce.stage_bytes;
    t->init_ns = rm->ce.st.init_ns;
    setProperty("nvga-ce-state", rm->ce.state, 32);
    setProperty("nvga-ce-init-step", rm->ce.init_step, 32);
    setProperty("nvga-ce-init-status", rm->ce.init_status, 32);
    if (t->ce_status == 0)
        t->callback_status = nvga_ce_test_callback(rm, &t->callback_ns);

    IOBufferMemoryDescriptor *a = IOBufferMemoryDescriptor::withOptions(kIODirectionInOut, bytes, page_size);
    IOBufferMemoryDescriptor *b = IOBufferMemoryDescriptor::withOptions(kIODirectionInOut, bytes, page_size);
    uint32_t h = 0;
    uint64_t granted = 0, t0 = 0;
    t->alloc_status = a && b ? be.vram_alloc(be.ctx, bytes, NVGA_LAYOUT_PITCH, &h, &granted) : NVGA_ST_LIMIT;
    if (t->alloc_status == 0) {
        uint32_t *pa = (uint32_t *) a->getBytesNoCopy(), *pb = (uint32_t *) b->getBytesNoCopy();
        const uint64_t words = bytes / 4, ca = (uint64_t) (uintptr_t) a, cb = (uint64_t) (uintptr_t) b;
        for (uint64_t i = 0; i < words; i++)
            pa[i] = pattern(i), pb[i] = 0;
        // 3: BAR1 against itself
        nvga_ce_set_mode(rm, NVGA_COPY_BAR1);
        t0 = now_ns(), t->bar1_on_status = be.copy(be.ctx, h, ca, bytes, 1), t->bar1_on_ns = now_ns() - t0;
        t0 = now_ns(), t->bar1_off_status = be.copy(be.ctx, h, cb, bytes, 0), t->bar1_off_ns = now_ns() - t0;
        t->compare_bar1 = !t->bar1_on_status && !t->bar1_off_status && same(pa, pb, words, &t->first_mismatch);
        // 4: the copy engine reads what BAR1 wrote
        for (uint64_t i = 0; i < words; i++)
            pb[i] = 0;
        nvga_ce_set_mode(rm, NVGA_COPY_CE);
        t0 = now_ns(), t->ce_off_status = be.copy(be.ctx, h, cb, bytes, 0), t->ce_off_ns = now_ns() - t0;
        t->compare_ce_read = !t->bar1_on_status && !t->ce_off_status && same(pa, pb, words, &t->first_mismatch);
        // 5: BAR1 reads what the copy engine wrote
        for (uint64_t i = 0; i < words; i++)
            pa[i] = ~pattern(i), pb[i] = 0;
        t0 = now_ns(), t->ce_on_status = be.copy(be.ctx, h, ca, bytes, 1), t->ce_on_ns = now_ns() - t0;
        nvga_ce_set_mode(rm, NVGA_COPY_BAR1);
        t0 = now_ns(), t->back_status = be.copy(be.ctx, h, cb, bytes, 0), t->back_ns = now_ns() - t0;
        t->compare_ce_write = !t->ce_on_status && !t->back_status && same(pa, pb, words, &t->first_mismatch);
        nvga_ce_set_mode(rm, NVGA_COPY_AUTO);
        be.vram_free(be.ctx, h);
    }
    OSSafeReleaseNULL(a);
    OSSafeReleaseNULL(b);
    const struct nvga_ce_stats *st = &rm->ce.st;
    t->submits = st->submits, t->drains = st->drains, t->waits = st->waits;
    t->wake_callback = st->wake_callback, t->wake_poll = st->wake_poll, t->already = st->already;
    t->timeouts = st->timeouts, t->register_failed = st->register_failed, t->orphans = st->orphans;
    setProperty("nvga-ce-state", rm->ce.state, 32);
}

void NVGAControl::selftestEnd(void)
{
    if (!st_sys)
        return;
    if (rm_open)
        nvga_plane_remove(core, NVGA_SELFTEST_SURFACE, 0);   // revokes every grant, frees the video memory
    OSSafeReleaseNULL(st_sys);
    st_task = nullptr;
}

void NVGAControl::taskGone(task_t task)
{
    IOLockLock(lock);
    if (st_sys && st_task == task)
        selftestEnd();
    if (rm_open)
        nvga_task_gone(core, (uint64_t) (uintptr_t) task);
    IOLockUnlock(lock);
}

// ---- the user client ----

bool NVGAControlUserClient::initWithTask(task_t owningTask, void *securityID, UInt32 type, OSDictionary *properties)
{
    if (!IOUserClient::initWithTask(owningTask, securityID, type, properties))
        return false;
    task = owningTask;
    return true;
}

bool NVGAControlUserClient::start(IOService *provider)
{
    owner = OSDynamicCast(NVGAControl, provider);
    return owner && IOUserClient::start(provider);
}

IOReturn NVGAControlUserClient::clientClose(void)
{
    if (owner)
        owner->taskGone(task);
    terminate();
    return kIOReturnSuccess;
}

IOReturn NVGAControlUserClient::clientDied(void)
{
    return clientClose();
}

IOReturn NVGAControlUserClient::externalMethod(uint32_t selector, IOExternalMethodArguments *args,
                                               IOExternalMethodDispatch *dispatch, OSObject *target, void *reference)
{
    (void) dispatch, (void) target, (void) reference;
    if (!owner)
        return kIOReturnNotAttached;
    switch (selector) {
    case NVGA_SEL_CAPS: {
        if (args->structureOutputSize != sizeof(struct nvga_caps))
            return kIOReturnBadArgument;
        struct nvga_caps c;
        bzero(&c, sizeof(c));
        c.abi_major = NVGA_ABI_MAJOR;
        c.abi_minor = NVGA_ABI_MINOR;
        c.caps = 0;   // A3a: no capability is announced until it is validated on the card
        const char *version = owner->ptrs.version;
        for (unsigned i = 0; i < 3; i++) {
            unsigned component = 0;
            while (version && *version >= '0' && *version <= '9') {
                component = component * 10u + (unsigned)(*version - '0');
                ++version;
            }
            c.rm_version[i] = component;
            if (version && *version == '.')
                ++version;
        }
        c.pci_vendor = owner->pci_vendor;
        c.pci_device = owner->pci_device;
        c.vram_budget = NVGA_CTL_BUDGET;
        c.max_grants_per_plane = NVGA_MAX_GRANTS;
        c.max_holds_per_plane = NVGA_MAX_HOLDS;
        bcopy(&c, args->structureOutput, sizeof(c));
        return kIOReturnSuccess;
    }
    case NVGA_SEL_SELFTEST: {
        if (args->structureInputSize != sizeof(struct nvga_selftest) ||
            args->structureOutputSize != sizeof(struct nvga_selftest))
            return kIOReturnBadArgument;
        struct nvga_selftest t;
        bcopy(args->structureInput, &t, sizeof(t));
        if (t.version != NVGA_SELFTEST_VERSION || t.mib == 0 || t.mib > NVGA_SELFTEST_MAX_MIB)
            return kIOReturnBadArgument;
        uint32_t mib = t.mib, client = t.client;
        bzero(&t, sizeof(t));
        t.version = NVGA_SELFTEST_VERSION, t.mib = mib, t.client = client;
        IOLockLock(owner->lock);
        owner->selftest(task, &t);
        IOLockUnlock(owner->lock);
        bcopy(&t, args->structureOutput, sizeof(t));
        return kIOReturnSuccess;
    }
    case NVGA_SEL_SELFTEST_CE: {
        if (args->structureInputSize != sizeof(struct nvga_selftest_ce) ||
            args->structureOutputSize != sizeof(struct nvga_selftest_ce))
            return kIOReturnBadArgument;
        struct nvga_selftest_ce t;
        bcopy(args->structureInput, &t, sizeof(t));
        if (t.version != NVGA_SELFTEST_CE_VERSION || t.mib == 0 || t.mib > NVGA_SELFTEST_MAX_MIB)
            return kIOReturnBadArgument;
        uint32_t mib = t.mib;
        bzero(&t, sizeof(t));
        t.version = NVGA_SELFTEST_CE_VERSION, t.mib = mib;
        IOLockLock(owner->lock);
        owner->selftestCE(&t);
        IOLockUnlock(owner->lock);
        bcopy(&t, args->structureOutput, sizeof(t));
        return kIOReturnSuccess;
    }
    case NVGA_SEL_SELFTEST_END:
        IOLockLock(owner->lock);
        if (owner->st_task == task)
            owner->selftestEnd();
        IOLockUnlock(owner->lock);
        return kIOReturnSuccess;
    }
    return kIOReturnUnsupported;
}
