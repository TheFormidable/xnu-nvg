/*
 * K-UVM tramo U3, IOKit side: /dev/nvidia-uvm over NVGRM (kernel/docs/K-UVM-nvgrm.md §6). XNU side only
 * (Kernel.framework, nvxnu_uvm.h), never an NVIDIA header.
 *
 * XnuNvgUVM is a nub under the GPU's XnuNvgRM, published only when the UVM backend started (nvidia-uvm's uvm_init).
 * native/uvm_fd.c finds it by class name and checks its XnuNvgUVMABI property. Each IOServiceOpen (type 0) is one open
 * of /dev/nvidia-uvm: an XnuNvgUVMC connection. A process in the sandbox may not open a client of XnuNvgUVM, and gets
 * the same XnuNvgUVMC through NVGAccelerator (nvxnu_uvm_new_client).
 */
#ifndef NVXNU_UVM_SERVICE_H
#define NVXNU_UVM_SERVICE_H

#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOLocks.h>

extern "C" {
#include "nvxnu_uvm.h"
}

class XnuNvgUVM : public IOService {
    OSDeclareDefaultStructors(XnuNvgUVM)

public:
    bool init(OSDictionary *dictionary = nullptr) override;
    void free(void) override;

    bool connAdd(void);    /* false once withdrawing: no new open */
    void connDrop(void);
    void withdraw(void);   /* no new open, and wait for every open connection to close */

private:
    IOLock *lock = nullptr;
    int     conns = 0;
    bool    withdrawing = false;
};

class XnuNvgUVMC : public IOUserClient {
    OSDeclareDefaultStructors(XnuNvgUVMC)

public:
    bool initWithTask(task_t owningTask, void *securityID, UInt32 type, OSDictionary *properties) override;
    bool start(IOService *provider) override;
    IOReturn clientClose(void) override;
    void free(void) override;
    IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *args, IOExternalMethodDispatch *dispatch,
                            OSObject *target, void *reference) override;
    /* Before start, by nvxnu_uvm_new_client: the nub this open is of, when another provider starts it. Retained. */
    void setNub(XnuNvgUVM *nub);

private:
    bool enter(void);
    void leave(void);

    struct nvxnu_uvm_conn conn = {nullptr, nullptr, -1};
    XnuNvgUVM *uvm = nullptr;   /* the nub, counted in connAdd while the connection is open */
    XnuNvgUVM *given = nullptr; /* setNub's reference; null on the direct open */
    task_t     task = nullptr;
    IOLock    *lock = nullptr;
    int        busy = 0;
    bool       open = false;
    bool       closing = false;
};

/* Called by XnuNvgRM (kpi/nvxnu_service.cpp): publish after the GPU service registered, withdraw in its stop before the
 * device is removed (UVM holds the GPU through RM clients of its own, so it goes first, as nvidia-uvm.ko before
 * nvidia.ko on Linux). Both on thread context, never on IOKit's matching thread. */
void nvxnu_uvm_publish(IOService *rm);
void nvxnu_uvm_withdraw(IOService *rm);
/* XnuNvgRM's "nvgRmNewClient", kind 2 (include/nvxnu_rmt_new.h): an XnuNvgUVMC for TASK on the nub published under RM,
 * initialised and neither attached nor started. kIOReturnNotReady when there is none. The reference in *out is the
 * caller's. */
IOReturn nvxnu_uvm_new_client(IOService *rm, task_t task, void *securityID, IOUserClient **out);

#endif
