// SPDX-License-Identifier: Apache-2.0
// Provenance: NVGA A8 (docs/NVGA-A8-sala-limpia.md), written from the clean-room specification (spec 02) and NVGA's
// own code only.
//
// NVGA A8: RM clients opened through the accelerator, the kext's side (spec 02 §2 and §3). The order, the results and
// the carriers' table are nvga_fam_rmc.c's (host-tested); this file gives them IOKit and NVGRM. Mac SDK only, like
// nvga_gate.cpp and nvga_surf.cpp: it uses IOKit beyond the family layer.
//
// NVGRM's side. The client must be NVGRM's own RMT user client (XnuNvgRMT): nvga_abi.h promises its very selectors,
// untranslated, and only NVGRM can open an RMT connection. NVGA cannot link against XnuNvgRM (it lives in the
// auxiliary KC, NVGRM in the Boot KC), so it asks the XnuNvgRM service on its own PCI function, as it asks for
// nvgRmPointers:
//
//     IOUserClient *uc = NULL;
//     rm->callPlatformFunction("nvgRmNewClient", false, task, (void *)(uintptr_t) kind, &uc, securityID);
//
// kIOReturnSuccess and uc: an XnuNvgRMT made for `task` and RM kind `kind` (0 control, 1 GPU), initialised with
// initWithTask, neither attached nor started (the reference is the caller's). Without an output pointer: nothing done,
// kIOReturnBadArgument (start() probes the call so, "nvga-rmc-rm"). Any other result is NVGRM's refusal, passed on to
// the opener as it is (spec 02 §2 step 2). The NVGRM of this tree does not answer "nvgRmNewClient" yet,
// and its XnuNvgRMT::start accepts only XnuNvgRM as provider: until both change (the proposal is in
// docs/NVGA-A8-sala-limpia.md §8), every RMT open is refused with what the call answers (kIOReturnUnsupported from the
// providers' chain), never faked.
#include "NVGAccelerator.h"
#include "nvga_fam.h"
#include "nvga_fam_rmc.h"
#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <IOKit/IOUserClient.h>

static_assert(NVGA_IOR_SUCCESS == kIOReturnSuccess, "IOReturn");
static_assert(NVGA_IOR_NO_MEMORY == (uint32_t) kIOReturnNoMemory, "IOReturn");
static_assert(NVGA_IOR_NO_RESOURCES == (uint32_t) kIOReturnNoResources, "IOReturn");
static_assert(NVGA_IOR_BAD_ARGUMENT == (uint32_t) kIOReturnBadArgument, "IOReturn");
static_assert(NVGA_IOR_UNSUPPORTED == (uint32_t) kIOReturnUnsupported, "IOReturn");
static_assert(NVGA_IOR_VM_ERROR == (uint32_t) kIOReturnVMError, "IOReturn");
static_assert(NVGA_IOR_INTERNAL_ERROR == (uint32_t) kIOReturnInternalError, "IOReturn");
static_assert(NVGA_IOR_NOT_READY == (uint32_t) kIOReturnNotReady, "IOReturn");
static_assert(NVGA_IOR_NOT_ATTACHED == (uint32_t) kIOReturnNotAttached, "IOReturn");
static_assert(NVGA_IOR_OVERRUN == (uint32_t) kIOReturnOverrun, "IOReturn");

#define NVGA_RMC_RM_FUNCTION "nvgRmNewClient"

// NVGA 0.6.0 (19th K1, F4): what the opener gets. The sandbox profiles allow a task to open the IOAccel family's user
// clients (and their subclasses: NVGADevice, NVGASharedUserClient pass), not NVGRM's XnuNvgRMT: "deny(1)
// iokit-open-user-client XnuNvgRMT" for WindowServer and NotificationCenter. So the RMT client NVGRM made stays under
// its carrier, and the opener holds this one, an IOAccelSharedUserClient2 by class only: none of the family's state is
// made or used (start, stop, free and the termination calls go straight to IOUserClient's), and every call is the
// XnuNvgRMT's own, forwarded as it came (its selectors take scalars only and resolve pointers in the opener's task,
// which made it). The same RM through another door; nothing is translated or answered here.
class NVGARMTClient final : public IOAccelSharedUserClient2 {
    OSDeclareDefaultStructors(NVGARMTClient)
public:
    bool start(IOService *provider) override { return IOUserClient::start(provider); }
    void stop(IOService *provider) override { IOUserClient::stop(provider); }
    bool requestTerminate(IOService *provider, IOOptionBits options) override
    {
        return IOUserClient::requestTerminate(provider, options);
    }
    bool didTerminate(IOService *provider, IOOptionBits options, bool *defer) override
    {
        return IOUserClient::didTerminate(provider, options, defer);
    }
    IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *args, IOExternalMethodDispatch *dispatch,
                            OSObject *target, void *reference) override
    {
        if (__atomic_load_n(&closed_, __ATOMIC_ACQUIRE) || !inner_)
            return kIOReturnNotOpen;
        return inner_->externalMethod(selector, args, dispatch, target, reference);   // the XnuNvgRMT's own answer
    }
    IOReturn clientClose() override
    {
        close_inner();
        terminate();
        return kIOReturnSuccess;
    }
    IOReturn connectClient(IOUserClient *) override { return kIOReturnUnsupported; }
    IOExternalMethod *getTargetAndMethodForIndex(IOService **, UInt32) override { return nullptr; }
    void free() override
    {
        close_inner();   // a client never closed (the opener's death without clientDied) still closes its RM file
        if (inner_)
            inner_->release();
        inner_ = nullptr;
        IOUserClient::free();
    }
    void set_inner(IOUserClient *uc) { inner_ = uc; }   // the reference nvga_rmc_open handed over, kept until free

private:
    void close_inner()
    {
        if (inner_ && !__atomic_exchange_n(&closed_, true, __ATOMIC_ACQ_REL))
            inner_->clientClose();   // NVGRM's close: calls in flight finish, mappings go, then the connection
    }
    IOUserClient *inner_;
    bool closed_;
};
OSDefineMetaClassAndStructors(NVGARMTClient, IOAccelSharedUserClient2)

// A carrier: an IOService with nothing of its own, child of the accelerator, parent of RMT clients (spec 02 §3).
class NVGARMCarrier final : public IOService {
    OSDeclareDefaultStructors(NVGARMCarrier)
};
OSDefineMetaClassAndStructors(NVGARMCarrier, IOService)

// One table, as NVGA has one accelerator (nvgak::accelerator()). The lock is made by the first start and kept for the
// kext's life (it stays loaded, nvga_gate.cpp), so that an open racing a stop never meets a freed lock.
static struct nvga_rmc g_rmc;
static IOLock *g_lock;
static NVGAccelerator *g_owner;   // the accelerator whose carriers the table holds; NULL when none
static bool g_rm_answers;         // NVGRM answered the probe of nvgRmNewClient at start (rmc_available)
static volatile uint32_t g_logged;

static void op_lock(void *) { IOLockLock(g_lock); }
static void op_unlock(void *) { IOLockUnlock(g_lock); }
static void op_wake(void *) { IOLockWakeup(g_lock, &g_rmc, false); }

// Spec 02 §2 step 1: the XnuNvgRM on the accelerator's own PCI function (NVGA's probe already required it there; a
// second GPU's RM would open the wrong card), retained.
static void *op_find_rm(void *ctx)
{
    IOService *pci = ((NVGAccelerator *) ctx)->getProvider();
    OSIterator *it = pci ? pci->getChildIterator(gIOServicePlane) : nullptr;
    IOService *found = nullptr;
    if (!it)
        return nullptr;
    while (OSObject *o = it->getNextObject()) {
        IOService *s = OSDynamicCast(IOService, o);
        if (s && s->metaCast("XnuNvgRM") && !s->isInactive()) {
            s->retain();
            found = s;
            break;
        }
    }
    it->release();
    return found;
}

static void op_put_rm(void *, void *rm) { ((IOService *) rm)->release(); }

static uint32_t op_new_client(void *, void *rm, void *task, void *security, uint32_t kind, void **uc)
{
    IOUserClient *c = nullptr;
    const IOReturn r = ((IOService *) rm)->callPlatformFunction(NVGA_RMC_RM_FUNCTION, false, task,
                                                                (void *) (uintptr_t) kind, &c, security);
    *uc = c;
    return (uint32_t) r;
}

static int op_attach(void *, void *uc, void *c) { return ((IOUserClient *) uc)->attach((IOService *) c); }
static int op_start(void *, void *uc, void *c) { return ((IOUserClient *) uc)->start((IOService *) c); }
static void op_detach(void *, void *uc, void *c) { ((IOUserClient *) uc)->detach((IOService *) c); }
static void op_release(void *, void *uc) { ((IOUserClient *) uc)->release(); }

// The contract's probe: without an output pointer NVGRM must answer kIOReturnBadArgument and do nothing. Any other
// answer (kIOReturnUnsupported from the providers' chain when NVGRM does not know the name) means RMT opens will be
// refused. Published as "nvga-rmc-rm"; it decides nothing by itself: every open asks NVGRM again.
static bool probe_rm(NVGAccelerator *a)
{
    void *rm = op_find_rm(a);
    if (!rm)
        return false;
    const IOReturn r = ((IOService *) rm)->callPlatformFunction(NVGA_RMC_RM_FUNCTION, false, nullptr, nullptr,
                                                                nullptr, nullptr);
    op_put_rm(a, rm);
    return r == kIOReturnBadArgument;
}

bool nvgak::rmc_available()
{
    NVGAccelerator *a = __atomic_load_n(&g_owner, __ATOMIC_ACQUIRE);
    return a && g_rm_answers && g_rmc.count;
}

bool nvgak::rmc_type(unsigned int type)
{
    return nvga_rmc_route(type, nullptr) == NVGA_RMC_RMT;
}

IOReturn nvgak::rmc_new_client(NVGAccelerator *a, task *owner, void *security, unsigned int type, IOUserClient **handler)
{
    if (handler)
        *handler = nullptr;
    if (!__atomic_load_n(&g_lock, __ATOMIC_ACQUIRE) || __atomic_load_n(&g_owner, __ATOMIC_ACQUIRE) != a) {
        NVGA_NOT_YET("rmc: RMT open before the carriers or after stop");
        return kIOReturnNotAttached;
    }
    const struct nvga_rmc_ops ops = { a, op_lock, op_unlock, op_wake, op_find_rm, op_put_rm, op_new_client,
                                      op_attach, op_start, op_detach, op_release };
    void *uc = nullptr;
    const uint32_t r = nvga_rmc_open(&g_rmc, &ops, owner, security, type, &uc);
    if (r == NVGA_IOR_SUCCESS) {
        NVGA_SLOT("rmc: RMT client under a carrier");
        IOUserClient *inner = (IOUserClient *) uc;
        NVGARMTClient *front = OSTypeAlloc(NVGARMTClient);
        // Under the inner client's carrier, never under the accelerator: IOService::attach sleeps up to 15 s and then
        // fails once a service has about 1019 children ("stalling for detach from NVGAccelerator", K1 17:42: every
        // open of WindowServer waited and its watchdog fired). The sandbox judges the client's class, not its provider.
        IOService *under = inner->getProvider() ? inner->getProvider() : (IOService *) a;
        bool ok = front && front->initWithTask(owner, security, type, nullptr) && front->attach(under);
        if (ok && !front->start(under)) {
            front->detach(under);
            ok = false;
        }
        if (!ok) {   // the RM file is closed again: nothing is left open behind a refused open
            NVGA_NOT_YET("rmc: NVGARMTClient could not be made");
            inner->clientClose();
            inner->release();
            if (front)
                front->release();
            return kIOReturnNoMemory;
        }
        front->set_inner(inner);
        NVGA_SLOT("rmc: RMT client opened through NVGARMTClient");
        *handler = front;
    } else {
        NVGA_NOT_YET("rmc: RMT open refused");
        if (__atomic_fetch_add(&g_logged, 1, __ATOMIC_RELAXED) < 16)
            IOLog("NVGA: A8: apertura RMT 0x%x rechazada: 0x%x\n", type, r);
    }
    return (IOReturn) r;
}

void nvgak::rmc_start(NVGAccelerator *a)
{
    if (!g_lock) {   // start() runs once at a time; the lock then stays
        IOLock *l = IOLockAlloc();
        if (!l) {
            IOLog("NVGA: A8: sin lock para los portadores; los clientes RMT se rechazan\n");
            return;
        }
        __atomic_store_n(&g_lock, l, __ATOMIC_RELEASE);
    }
    IOLockLock(g_lock);
    if (g_owner) {
        IOLockUnlock(g_lock);
        IOLog("NVGA: A8: otro acelerador ya tiene los portadores\n");
        return;
    }
    nvga_rmc_init(&g_rmc);
    IOLockUnlock(g_lock);
    // init, attach, start each; the first that fails ends the creation, and those made serve (spec 02 §3)
    uint32_t made = 0;
    for (uint32_t i = 0; i < NVGA_RMC_CARRIERS; i++) {
        NVGARMCarrier *c = OSTypeAlloc(NVGARMCarrier);
        bool ok = c && c->init();
        if (ok) {
            c->setProperty("nvga-rmc-carrier", (unsigned long long) i, 32);
            ok = c->attach(a);
            if (ok && !c->start(a)) {
                c->detach(a);
                ok = false;
            }
        }
        IOLockLock(g_lock);
        if (ok)
            ok = nvga_rmc_add_carrier(&g_rmc, c);
        if (!ok)
            nvga_rmc_seal(&g_rmc);
        IOLockUnlock(g_lock);
        if (!ok) {
            if (c) {
                if (c->getProvider() == a)
                    c->terminate();
                c->release();
            }
            IOLog("NVGA: A8: el portador %u no se pudo crear; se usan %u\n", i, made);
            break;
        }
        made++;
    }
    a->setProperty("nvga-rmc-carriers", (unsigned long long) made, 32);
    g_rm_answers = probe_rm(a);
    a->setProperty("nvga-rmc-rm", g_rm_answers ? NVGA_RMC_RM_FUNCTION : "sin " NVGA_RMC_RM_FUNCTION);
    __atomic_store_n(&g_owner, a, __ATOMIC_RELEASE);
}

void nvgak::rmc_stop(NVGAccelerator *a)
{
    IOLock *l = __atomic_load_n(&g_lock, __ATOMIC_ACQUIRE);
    void *out[NVGA_RMC_CARRIERS];
    if (!l)
        return;
    IOLockLock(l);
    if (g_owner != a) {
        IOLockUnlock(l);
        return;
    }
    if (!nvga_rmc_close(&g_rmc))
        while (!nvga_rmc_drained(&g_rmc))   // opens in flight finish (each wakes the last time it leaves)
            IOLockSleep(l, &g_rmc, THREAD_UNINT);
    const uint32_t n = nvga_rmc_take(&g_rmc, out);
    __atomic_store_n(&g_owner, (NVGAccelerator *) nullptr, __ATOMIC_RELEASE);
    IOLockUnlock(l);
    // The accelerator's termination terminates its children; a carrier still active (a stop without it) is asked to
    // go. Either way the RMT clients under it go with it, and NVGA's references are given back.
    for (uint32_t i = 0; i < n; i++) {
        IOService *c = (IOService *) out[i];
        if (!c->isInactive())
            c->terminate();
        c->release();
    }
}
