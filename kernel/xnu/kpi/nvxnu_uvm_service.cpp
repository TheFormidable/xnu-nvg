/*
 * K-UVM tramo U3, IOKit side: the XnuNvgUVM nub and its XnuNvgUVMC connections (kernel/docs/K-UVM-nvgrm.md §6).
 * XNU side only: Kernel.framework and nvxnu_uvm.h. Compiles only on the Mac; loading it is a K1 boot with UVM (U4).
 *
 * What a connection does with a call is src/nvxnu_uvm_conn.c (tested on the host); this file adds what Linux's VFS
 * gives /dev/nvidia-uvm: the open and the last release, calls in flight finishing before the release, and the release
 * when the process dies (IOKit calls clientClose then too).
 *
 * The UVM backend starts once, at the first GPU service that publishes it, and stops when that service withdraws it.
 * nvidia-uvm serves every GPU from one /dev/nvidia-uvm; with the one RTX 5050 of K1 the nub lives under its XnuNvgRM.
 */
#include <IOKit/IOLib.h>
#include <IOKit/IOKitKeys.h>
#include <kern/task.h>
#include "nvxnu_uvm_service.h"

OSDefineMetaClassAndStructors(XnuNvgUVM, IOService)
OSDefineMetaClassAndStructors(XnuNvgUVMC, IOUserClient)

/* --- the nub ------------------------------------------------------------------------------------------------- */

bool XnuNvgUVM::init(OSDictionary *dictionary)
{
    if (!IOService::init(dictionary))
        return false;
    lock = IOLockAlloc();
    return lock != nullptr;
}

void XnuNvgUVM::free(void)
{
    if (lock != nullptr)
        IOLockFree(lock);
    lock = nullptr;
    IOService::free();
}

bool XnuNvgUVM::connAdd(void)
{
    bool ok;

    IOLockLock(lock);
    ok = !withdrawing;
    if (ok)
        conns++;
    IOLockUnlock(lock);
    return ok;
}

void XnuNvgUVM::connDrop(void)
{
    IOLockLock(lock);
    if (--conns == 0)
        IOLockWakeup(lock, &conns, false);
    IOLockUnlock(lock);
}

/* As the RM's device removal waits for its last RMT connection: the processes close /dev/nvidia-uvm first. */
void XnuNvgUVM::withdraw(void)
{
    IOLockLock(lock);
    withdrawing = true;
    while (conns != 0)
        IOLockSleep(lock, &conns, THREAD_UNINT);
    IOLockUnlock(lock);
}

static XnuNvgUVM *uvm_nub;        /* published nub, or null */
static IOService *uvm_owner;      /* the XnuNvgRM it hangs from */

void nvxnu_uvm_publish(IOService *rm)
{
    XnuNvgUVM *nub;
    int rc;

    if (uvm_nub != nullptr)
        return;  /* one /dev/nvidia-uvm for every GPU */
    rc = nvxnu_uvm_start();
    if (rc != 0) {
        /* Before U2 links nvidia-uvm this is -ENODEV: no UVM, no service, as Linux without nvidia-uvm.ko. */
        IOLog("XnuNvgRM: UVM not started (%d); /dev/nvidia-uvm is absent\n", rc);
        rm->setProperty("xnvg-uvm", "absent");
        return;
    }
    nub = new XnuNvgUVM;
    if (nub == nullptr || !nub->init()) {
        if (nub != nullptr)
            nub->release();
        nvxnu_uvm_stop();
        rm->setProperty("xnvg-uvm", "no memory");
        return;
    }
    nub->setProperty(kIOUserClientClassKey, "XnuNvgUVMC");
    nub->setProperty("XnuNvgUVMABI", (unsigned long long)NVXNU_UVM_ABI, 32);
    nub->setProperty("XnuNvgUVMFault", (unsigned long long)NVXNU_UVM_FAULT_LEVEL, 32);
    if (!nub->attach(rm)) {
        nub->release();
        nvxnu_uvm_stop();
        rm->setProperty("xnvg-uvm", "attach failed");
        return;
    }
    uvm_nub = nub;
    uvm_owner = rm;
    rm->setProperty("xnvg-uvm", "ready");
    nub->registerService();  /* native/uvm_fd.c finds it by class name from now on */
}

void nvxnu_uvm_withdraw(IOService *rm)
{
    XnuNvgUVM *nub = uvm_nub;

    if (nub == nullptr || uvm_owner != rm)
        return;
    nub->withdraw();          /* no new open; every open closed */
    nub->terminate(kIOServiceSynchronous);  /* unpublishes it and detaches it from rm */
    uvm_nub = nullptr;
    uvm_owner = nullptr;
    nub->release();
    nvxnu_uvm_stop();         /* uvm_exit: UVM lets go of the GPU before the RM removes it */
    rm->setProperty("xnvg-uvm", "stopped");
}

IOReturn nvxnu_uvm_new_client(IOService *rm, task_t task, void *securityID, IOUserClient **out)
{
    OSIterator *children = rm->getClientIterator();  /* not uvm_nub: a withdrawal on another thread may be letting it go */
    XnuNvgUVM *nub = nullptr;
    XnuNvgUVMC *c;

    *out = nullptr;
    if (children == nullptr)
        return kIOReturnNotReady;
    while (OSObject *o = children->getNextObject()) {
        nub = OSDynamicCast(XnuNvgUVM, o);
        if (nub != nullptr && !nub->isInactive())
            break;
        nub = nullptr;
    }
    c = nub != nullptr ? OSTypeAlloc(XnuNvgUVMC) : nullptr;
    if (c != nullptr)
        c->setNub(nub);
    children->release();
    if (nub == nullptr)
        return kIOReturnNotReady;
    if (c == nullptr)
        return kIOReturnNoMemory;
    if (!c->initWithTask(task, securityID, 0, nullptr)) {
        c->release();
        return kIOReturnNoMemory;
    }
    *out = c;
    return kIOReturnSuccess;
}

/* --- one open of /dev/nvidia-uvm ------------------------------------------------------------------------------ */

void XnuNvgUVMC::setNub(XnuNvgUVM *nub)
{
    if (given != nullptr)
        return;
    nub->retain();
    given = nub;
}

bool XnuNvgUVMC::initWithTask(task_t owningTask, void *securityID, UInt32 type, OSDictionary *properties)
{
    if (type != 0)
        return false;
    if (!IOUserClient::initWithTask(owningTask, securityID, type, properties))
        return false;
    lock = IOLockAlloc();
    if (lock == nullptr)
        return false;
    task = owningTask;
    return true;
}

/* Linux's /dev/nvidia-uvm is world-accessible (0666): no entitlement is asked here, as for XnuNvgRMT. */
bool XnuNvgUVMC::start(IOService *provider)
{
    XnuNvgUVM *nub = given != nullptr ? given : OSDynamicCast(XnuNvgUVM, provider);
    int rc;

    if (nub == nullptr || nub->isInactive() || !IOUserClient::start(provider))
        return false;
    if (!nub->connAdd()) {
        IOUserClient::stop(provider);
        return false;
    }
    rc = nvxnu_uvm_conn_open(&conn, task);
    if (rc != 0) {
        IOLog("XnuNvgUVM: open failed (%d)\n", rc);
        nub->connDrop();
        IOUserClient::stop(provider);
        return false;
    }
    uvm = nub;
    open = true;
    return true;
}

bool XnuNvgUVMC::enter(void)
{
    bool ok;

    IOLockLock(lock);
    ok = !closing && open;
    if (ok)
        busy++;
    IOLockUnlock(lock);
    return ok;
}

void XnuNvgUVMC::leave(void)
{
    IOLockLock(lock);
    if (--busy == 0)
        IOLockWakeup(lock, &busy, false);
    IOLockUnlock(lock);
}

/* uvm_release, on close and when the process dies; ioctls in flight finish first. */
IOReturn XnuNvgUVMC::clientClose(void)
{
    bool was_open;

    IOLockLock(lock);
    if (closing) { IOLockUnlock(lock); return kIOReturnSuccess; }
    closing = true;
    while (busy != 0)
        IOLockSleep(lock, &busy, THREAD_UNINT);
    was_open = open;
    open = false;
    IOLockUnlock(lock);
    if (was_open) {
        nvxnu_uvm_conn_close(&conn);
        uvm->connDrop();
    }
    terminate();
    return kIOReturnSuccess;
}

void XnuNvgUVMC::free(void)
{
    if (open) {  /* never closed: start succeeded but IOKit dropped the connection before clientClose */
        nvxnu_uvm_conn_close(&conn);
        uvm->connDrop();
        open = false;
    }
    if (given != nullptr)
        given->release();
    given = nullptr;
    if (lock != nullptr)
        IOLockFree(lock);
    lock = nullptr;
    IOUserClient::free();
}

IOReturn XnuNvgUVMC::externalMethod(uint32_t selector, IOExternalMethodArguments *args,
                                    IOExternalMethodDispatch *dispatch, OSObject *target, void *reference)
{
    enum nvxnu_uvmc_status st;
    IOReturn ret;

    (void)dispatch;
    (void)target;
    (void)reference;
    if (!args || (args->scalarInputCount && !args->scalarInput) ||
        (args->scalarOutputCount && !args->scalarOutput))
        return kIOReturnBadArgument;
    if (args->structureInputSize != 0 || args->structureOutputSize != 0 || args->structureInputDescriptor != nullptr ||
        args->structureOutputDescriptor != nullptr)
        return kIOReturnBadArgument;
    /* The parameter address is in the opener's address space, and nvidia-uvm copies through the calling thread's map:
     * a connection sent to another task is not used from there. */
    if (current_task() != task)
        return kIOReturnNotPermitted;
    if (!enter())
        return kIOReturnNotOpen;
    st = nvxnu_uvm_conn_call(&conn, selector, args->scalarInput, args->scalarInputCount, args->scalarOutput,
                             args->scalarOutputCount);
    leave();
    switch (st) {
    case NVXNU_UVMC_OK:           ret = kIOReturnSuccess; break;
    case NVXNU_UVMC_BAD_ARGUMENT: ret = kIOReturnBadArgument; break;
    case NVXNU_UVMC_NOT_OPEN:     ret = kIOReturnNotOpen; break;
    case NVXNU_UVMC_BUSY:         ret = kIOReturnBusy; break;
    case NVXNU_UVMC_NO_MEMORY:    ret = kIOReturnNoMemory; break;
    default:                      ret = kIOReturnError; break;
    }
    return ret;
}
