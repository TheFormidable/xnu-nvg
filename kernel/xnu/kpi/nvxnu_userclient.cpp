/*
 * XNU layer for NVIDIA's RM (K0f, third slice): the RMT user client, the nvg-kernel adapter's side of
 * include/rmt_abi.h (R1-R4, R7). XNU side only: Kernel.framework and nvxnu_glue.h. Compiles only on the Mac; loading
 * it is K1, which is not authorised.
 *
 * Linux's /dev/nvidiactl and /dev/nvidiaN are this client's two types; its connection index is the "fd" the RM knows
 * (R4). An escape names the argument by address in the calling task, and the kernel copies it in and back as
 * nvidia_ioctl does (R3). Mapping RM memory into the process (R5) is the next slice.
 *
 * Selectors (scalars only, so the ABI does not depend on IOKit's structure limits):
 *   0 caps          out: version major, version minor, capability bits
 *   1 rm            in: escape, user address, size        out: positive Linux errno, 0 on success
 *   2 client index  out: index
 *   3 event wait    in: timeout in ns                     out: 0 event queued, 1 interrupted, 2 timed out
 */
#include <IOKit/IOLib.h>
#include <IOKit/IOMemoryDescriptor.h>
#include "nvxnu_service.h"

extern "C" {
#include "nvxnu_kpi.h"
#include "nvxnu_glue.h"
}

OSDefineMetaClassAndStructors(XnuNvgRMT, IOUserClient)

#define RMT_KIND_CONTROL 0u
#define RMT_KIND_DEVICE  1u

bool XnuNvgRMT::initWithTask(task_t owningTask, void *securityID, UInt32 type, OSDictionary *properties)
{
    if (type != RMT_KIND_CONTROL && type != RMT_KIND_DEVICE)
        return false;
    if (!IOUserClient::initWithTask(owningTask, securityID, type, properties))
        return false;
    lock = IOLockAlloc();
    if (lock == nullptr)
        return false;
    task = owningTask;
    kind = type;
    return true;
}

/* Linux's open: /dev/nvidiactl and /dev/nvidiaN are world-accessible (0666), so no entitlement is asked here. */
bool XnuNvgRMT::start(IOService *provider)
{
    XnuNvgRM *rm = OSDynamicCast(XnuNvgRM, provider);
    int err = 0;

    if (rm == nullptr || !IOUserClient::start(provider))
        return false;
    if (kind == RMT_KIND_DEVICE && rm->rmDevice() == nullptr) {
        IOUserClient::stop(provider);
        return false;
    }
    conn = nvxnu_rmt_open(kind == RMT_KIND_DEVICE ? rm->rmDevice() : nullptr, &err);
    if (conn == nullptr) {
        IOLog("NVRM-xnu: RMT open failed (%d)\n", err);
        IOUserClient::stop(provider);
        return false;
    }
    return true;
}

bool XnuNvgRMT::enter(void)
{
    bool ok;

    IOLockLock(lock);
    ok = !closing && conn != nullptr;
    if (ok)
        busy++;
    IOLockUnlock(lock);
    return ok;
}

void XnuNvgRMT::leave(void)
{
    IOLockLock(lock);
    if (--busy == 0)
        IOLockWakeup(lock, &busy, false);
    IOLockUnlock(lock);
}

/* Linux's release of the last file reference: called on close and when the process dies. Calls in flight finish
 * first, so the RM never sees a connection go away under an escape. */
IOReturn XnuNvgRMT::clientClose(void)
{
    void *c;

    IOLockLock(lock);
    closing = true;
    while (busy != 0)
        IOLockSleep(lock, &busy, THREAD_UNINT);
    c = conn;
    conn = nullptr;
    IOLockUnlock(lock);
    if (c != nullptr)
        nvxnu_rmt_close(c);
    terminate();
    return kIOReturnSuccess;
}

void XnuNvgRMT::free(void)
{
    if (conn != nullptr) {  /* never started its close (start failed after the open) */
        nvxnu_rmt_close(conn);
        conn = nullptr;
    }
    if (lock != nullptr)
        IOLockFree(lock);
    lock = nullptr;
    IOUserClient::free();
}

/* R3: copy in, run the escape, copy back (unless the copy-in itself failed), as nvidia_ioctl. */
static uint64_t rm_escape(void *conn, task_t task, uint32_t escape, mach_vm_address_t uaddr, uint64_t size)
{
    IOMemoryDescriptor *md;
    void *buf;
    int rc;

    if (size == 0 || size > NVXNU_RMT_MAX_ARG)
        return NVXNU_EINVAL;
    md = IOMemoryDescriptor::withAddressRange(uaddr, size, kIODirectionOutIn, task);
    if (md == nullptr)
        return NVXNU_EFAULT;
    if (md->prepare() != kIOReturnSuccess) {
        md->release();
        return NVXNU_EFAULT;
    }
    buf = IOMalloc((vm_size_t)size);
    if (buf == nullptr) {
        md->complete();
        md->release();
        return NVXNU_ENOMEM;
    }
    if (md->readBytes(0, buf, (IOByteCount)size) != size) {
        rc = -NVXNU_EFAULT;
    } else {
        rc = nvxnu_rmt_ioctl(conn, escape, buf, (unsigned int)size);
        if (md->writeBytes(0, buf, (IOByteCount)size) != size)
            rc = -NVXNU_EFAULT;
    }
    IOFree(buf, (vm_size_t)size);
    md->complete();
    md->release();
    return (uint64_t)(-rc);
}

IOReturn XnuNvgRMT::externalMethod(uint32_t selector, IOExternalMethodArguments *args,
                                   IOExternalMethodDispatch *dispatch, OSObject *target, void *reference)
{
    IOReturn ret = kIOReturnSuccess;

    (void)dispatch;
    (void)target;
    (void)reference;
    if (args->structureInputSize != 0 || args->structureOutputSize != 0 || args->structureInputDescriptor != nullptr ||
        args->structureOutputDescriptor != nullptr)
        return kIOReturnBadArgument;
    if (!enter())
        return kIOReturnNotOpen;

    switch (selector) {
    case 0:  /* caps */
        if (args->scalarInputCount != 0 || args->scalarOutputCount != 3) {
            ret = kIOReturnBadArgument;
            break;
        }
        args->scalarOutput[0] = 1;  /* RMT 1.1 */
        args->scalarOutput[1] = 1;
        args->scalarOutput[2] = 0;  /* no optional capability yet: no token map, event reason, health or surfaces */
        break;
    case 1:  /* rm */
        if (args->scalarInputCount != 3 || args->scalarOutputCount != 1 || args->scalarInput[0] > 0xff) {
            ret = kIOReturnBadArgument;
            break;
        }
        args->scalarOutput[0] = rm_escape(conn, task, (uint32_t)args->scalarInput[0],
                                          (mach_vm_address_t)args->scalarInput[1], args->scalarInput[2]);
        break;
    case 2:  /* client index */
        if (args->scalarInputCount != 0 || args->scalarOutputCount != 1) {
            ret = kIOReturnBadArgument;
            break;
        }
        args->scalarOutput[0] = (uint64_t)nvxnu_rmt_index(conn);
        break;
    case 3:  /* event wait */
        if (args->scalarInputCount != 1 || args->scalarOutputCount != 1) {
            ret = kIOReturnBadArgument;
            break;
        }
        args->scalarOutput[0] = (uint64_t)nvxnu_rmt_event_wait(conn, args->scalarInput[0]);
        break;
    default:
        ret = kIOReturnUnsupported;
        break;
    }
    leave();
    return ret;
}
