/*
 * XNU layer for NVIDIA's RM (K0f, third slice): the RMT user client, the nvg-kernel adapter's side of
 * include/rmt_abi.h (R1-R4, R7). XNU side only: Kernel.framework and nvxnu_glue.h. Compiles only on the Mac; loading
 * it is K1, which is not authorised.
 *
 * Linux's /dev/nvidiactl and /dev/nvidiaN are this client's two types; its connection index is the "fd" the RM knows
 * (R4). An escape names the argument by address in the calling task, and the kernel copies it in and back as
 * nvidia_ioctl does (R3). R5 maps what the connection's latest map escape validated, as Linux's mmap of that file.
 *
 * Selectors (scalars only, so the ABI does not depend on IOKit's structure limits):
 *   0 caps          out: version major, version minor, capability bits
 *   1 rm            in: escape, user address, size        out: positive Linux errno, 0 on success
 *   2 client index  out: index
 *   3 event wait    in: timeout in ns                     out: 0 event queued, 1 interrupted, 2 timed out
 *   4 map           in: length, flags (RMT_MAP_*)          out: positive Linux errno, address
 *   5 unmap         in: address                           out: positive Linux errno
 */
#include <IOKit/IOLib.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <kern/task.h>
#include "nvxnu_service.h"

extern "C" {
#include "nvxnu_kpi.h"
#include "nvxnu_glue.h"
}

OSDefineMetaClassAndStructors(XnuNvgRMT, IOUserClient)

#define RMT_MAP_READ_ONLY    0x1u  /* include/rmt_abi.h */
#define RMT_MAP_PAGE_ROUNDED 0x2u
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

void XnuNvgRMT::setCreator(XnuNvgRM *rm)
{
    if (rm == nullptr || creator != nullptr)
        return;
    rm->retain();
    creator = rm;
}

/* Linux's open: /dev/nvidiactl and /dev/nvidiaN are world-accessible (0666), so no entitlement is asked here.
 * The direct open has XnuNvgRM as provider. A client made by "nvgRmNewClient" (NVGA A8 §8.1) has NVGAccelerator's
 * carrier as provider and uses the XnuNvgRM that made it, which must still be active; everything after is the same. */
bool XnuNvgRMT::start(IOService *provider)
{
    XnuNvgRM *rm = OSDynamicCast(XnuNvgRM, provider);
    int err = 0;

    if (rm == nullptr && creator != nullptr && provider != nullptr && !creator->isInactive())
        rm = creator;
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
    nvxnu_rmt_set_owner(conn, task);  /* NVGAccelerator's ownership queries (nvg_rm_ptrs.h) */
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
    Mapping *m;

    IOLockLock(lock);
    if (closing) { IOLockUnlock(lock); return kIOReturnSuccess; }
    closing = true;          /* one closer owns cancellation and teardown */
    c = conn;
    IOLockUnlock(lock);
    nvxnu_rmt_cancel_waits(c);  /* a thread blocked in an event wait leaves it now, not at its timeout */
    IOLockLock(lock);
    while (busy != 0)
        IOLockSleep(lock, &busy, THREAD_UNINT);
    c = conn;
    conn = nullptr;
    m = maps;
    maps = nullptr;
    IOLockUnlock(lock);
    while (m != nullptr) {  /* the process's mappings go before its connection, as its VMAs before the file */
        Mapping *next = m->next;

        nvxnu_kpi_unmap_user(m->umap);
        nvxnu_rmt_map_put(m->rm);
        IOFree(m, sizeof(*m));
        m = next;
    }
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
    if (creator != nullptr) {  /* NVGA A8 §8.1: setCreator's reference, whether start ran, failed or never came */
        creator->release();
        creator = nullptr;
    }
    if (lock != nullptr)
        IOLockFree(lock);
    lock = nullptr;
    IOUserClient::free();
}

/* R3: copy in, run the escape, copy back (unless the copy-in itself failed), as nvidia_ioctl. */
static volatile UInt32 memMapLogged;  /* mapRM logged its first mapping of system memory through its buffer */

static uint64_t rm_escape(void *conn, task_t task, uint32_t escape, mach_vm_address_t uaddr, uint64_t size)
{
    IOMemoryDescriptor *md;
    void *buf;
    int rc;

    if (!uaddr || size == 0 || size > NVXNU_RMT_MAX_ARG || size > ~(uint64_t)0 - uaddr)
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

/* R5: the length is the process's request; without RMT_MAP_PAGE_ROUNDED it must already be whole pages. */
uint64_t XnuNvgRMT::mapRM(uint64_t length, uint64_t flags, uint64_t *address)
{
    struct nvxnu_map *rm;
    Mapping *m;
    uint64_t len = length;
    int err = 0;

    *address = 0;
    if ((flags & ~(uint64_t)(RMT_MAP_READ_ONLY | RMT_MAP_PAGE_ROUNDED)) != 0 || length == 0)
        return NVXNU_EINVAL;
    if (flags & RMT_MAP_PAGE_ROUNDED) {
        if (length > ~(uint64_t)0 - PAGE_MASK)
            return NVXNU_EINVAL;
        len = (length + PAGE_MASK) & ~(uint64_t)PAGE_MASK;
    }
    else if (length & PAGE_MASK)
        return NVXNU_EINVAL;
    rm = nvxnu_rmt_map_get(conn, len, &err);
    if (rm == nullptr)
        return (uint64_t)(-err);
    m = (Mapping *)IOMalloc(sizeof(*m));
    if (m == nullptr) {
        nvxnu_rmt_map_put(rm);
        return NVXNU_ENOMEM;
    }
    m->rm = rm;
    m->umap = nullptr;
    if (rm->mem != nullptr) {  /* system memory in one piece: its own buffer, not its pages one by one */
        m->umap = nvxnu_kpi_map_user_mem(task, rm->mem, rm->mem_offset, len, rm->cache,
                                         rm->read_only || (flags & RMT_MAP_READ_ONLY), (unsigned long long *)&m->address);
        if (m->umap == nullptr) {  /* the pages one by one, as before */
            IOLog("XnuNvgRM: mapping %llu bytes of system memory through its buffer failed; mapping its pages\n",
                  (unsigned long long)len);
            const int rc = nvxnu_rmt_map_ranges(rm, len);
            if (rc != 0) {
                nvxnu_rmt_map_put(rm);
                IOFree(m, sizeof(*m));
                return (uint64_t)(-rc);
            }
        } else if (OSCompareAndSwap(0, 1, &memMapLogged)) {  /* once per boot: the new path is in use */
            IOLog("XnuNvgRM: system memory mapped through its buffer (first: %llu bytes)\n", (unsigned long long)len);
        }
    }
    if (m->umap == nullptr && rm->mem == nullptr && rm->ranges != nullptr && rm->count != 0)
        m->umap = nvxnu_kpi_map_user(task, (const unsigned long long *)rm->ranges, rm->count, rm->cache,
                                     rm->read_only || (flags & RMT_MAP_READ_ONLY), (unsigned long long *)&m->address);
    if (m->umap == nullptr) {
        nvxnu_rmt_map_put(rm);
        IOFree(m, sizeof(*m));
        return NVXNU_EAGAIN;
    }
    IOLockLock(lock);
    m->next = maps;
    maps = m;
    IOLockUnlock(lock);
    *address = m->address;
    return 0;
}

uint64_t XnuNvgRMT::unmapRM(uint64_t address)
{
    Mapping **pp, *m = nullptr;

    IOLockLock(lock);
    for (pp = &maps; *pp != nullptr; pp = &(*pp)->next) {
        if ((*pp)->address == address) {
            m = *pp;
            *pp = m->next;
            break;
        }
    }
    IOLockUnlock(lock);
    if (m == nullptr)
        return NVXNU_EINVAL;
    nvxnu_kpi_unmap_user(m->umap);
    nvxnu_rmt_map_put(m->rm);  /* the allocation it held may go now */
    IOFree(m, sizeof(*m));
    return 0;
}

IOReturn XnuNvgRMT::externalMethod(uint32_t selector, IOExternalMethodArguments *args,
                                   IOExternalMethodDispatch *dispatch, OSObject *target, void *reference)
{
    IOReturn ret = kIOReturnSuccess;

    (void)dispatch;
    (void)target;
    (void)reference;
    if (!args || (args->scalarInputCount && !args->scalarInput) ||
        (args->scalarOutputCount && !args->scalarOutput))
        return kIOReturnBadArgument;
    if (args->structureInputSize != 0 || args->structureOutputSize != 0 || args->structureInputDescriptor != nullptr ||
        args->structureOutputDescriptor != nullptr)
        return kIOReturnBadArgument;
    /* RM escape payloads and mappings belong to the opening task. */
    if (current_task() != task)
        return kIOReturnNotPermitted;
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
    case 264:  /* the same, under a number Safari's GPU-process sandbox lets through to an IOAccelerator's clients
                * (NVGA's door forwards here as it came): 3 is filtered there */
        if (args->scalarInputCount != 1 || args->scalarOutputCount != 1) {
            ret = kIOReturnBadArgument;
            break;
        }
        args->scalarOutput[0] = (uint64_t)nvxnu_rmt_event_wait(conn, args->scalarInput[0]);
        break;
    case 4:  /* map */
        if (args->scalarInputCount != 2 || args->scalarOutputCount != 2) {
            ret = kIOReturnBadArgument;
            break;
        }
        args->scalarOutput[0] = mapRM(args->scalarInput[0], args->scalarInput[1], &args->scalarOutput[1]);
        break;
    case 5:  /* unmap */
        if (args->scalarInputCount != 1 || args->scalarOutputCount != 1) {
            ret = kIOReturnBadArgument;
            break;
        }
        args->scalarOutput[0] = unmapRM(args->scalarInput[0]);
        break;
    default:
        ret = kIOReturnUnsupported;
        break;
    }
    leave();
    return ret;
}
