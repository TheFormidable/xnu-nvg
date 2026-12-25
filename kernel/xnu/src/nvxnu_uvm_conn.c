/*
 * K-UVM tramo U3: one XnuNvgUVM connection, the contract of 2508c38b:docs/historico/diseno/K-UVM-nvgrm.md §6 (the one native/uvm_fd.c
 * already speaks with NVGUVM ABI 2). Plain C, no NVIDIA or Apple header, so host/test_uvm_conn.c tests it as is.
 *
 * - SET_FD (0xFFFF0001), one scalar in, none out: the descriptor number of this open in the process, once. A second
 *   SET_FD is kIOReturnBusy, which native/uvm_fd.c reads as EBUSY (the call has no out scalar).
 * - MMAP (0xFFFF0002), four scalars in (addr, len, prot, offset), one out (0 or -errno): Linux's mmap of the uvm fd
 *   with MAP_SHARED|MAP_FIXED, which uvm_mmap answers. MUNMAP (0xFFFF0003), two in (addr, len), one out.
 * - FAULT (0xFFFF0004, XnuNvgUVMFault 1), two in (addr, write), one out: the page fault of a managed mapping (uvm_vm_fault).
 * - Any other selector is the ioctl command: one scalar in (the parameter address in the task), one out (what
 *   uvm_unlocked_ioctl returned). nvidia-uvm validates the command and the address itself; nothing is refused here
 *   that Linux's /dev/nvidia-uvm would accept, and nothing is answered here in its place.
 */
#include "nvxnu_uvm.h"

#define UVMC_ENOMEM 12   /* Linux errnos, as nvxnu_glue.h; this file includes no other header */
#define UVMC_EBUSY  16
#define UVMC_EINVAL 22

int nvxnu_uvm_conn_open(struct nvxnu_uvm_conn *c, void *task)
{
    int err = 0;

    c->file = 0;
    c->task = task;
    c->fd = -1;
    c->file = nvxnu_uvm_open(&err);
    if (c->file == 0)
        return err != 0 ? err : -UVMC_EINVAL;
    return 0;
}

void nvxnu_uvm_conn_close(struct nvxnu_uvm_conn *c)
{
    void *f = c->file;

    c->file = 0;
    if (f != 0)
        nvxnu_uvm_release(f);
}

enum nvxnu_uvmc_status nvxnu_uvm_conn_call(struct nvxnu_uvm_conn *c, unsigned int selector, const unsigned long long *in,
                                           unsigned int nin, unsigned long long *out, unsigned int nout)
{
    if (!c || c->file == 0)
        return NVXNU_UVMC_NOT_OPEN;
    if (selector == NVXNU_UVM_SELECTOR_SET_FD) {
        int rc;

        /* native/uvm_fd.c: IOConnectCallScalarMethod(conn, SET_FD, &fd, 1, 0, 0) */
        if (nin != 1 || nout != 0 || !in || in[0] > 0x7fffffffu)
            return NVXNU_UVMC_BAD_ARGUMENT;
        int expected = -1;
        if (!__atomic_compare_exchange_n(&c->fd, &expected, -2, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            return NVXNU_UVMC_BUSY; /* -2: a bind is in progress, -1: unbound */
        rc = nvxnu_uvm_bind_fd(c->file, c->task, (int)in[0]);
        __atomic_store_n(&c->fd, rc == 0 ? (int)in[0] : -1, __ATOMIC_RELEASE);
        if (rc == -UVMC_EBUSY)
            return NVXNU_UVMC_BUSY;
        if (rc == -UVMC_ENOMEM)
            return NVXNU_UVMC_NO_MEMORY;
        if (rc == -UVMC_EINVAL)
            return NVXNU_UVMC_BAD_ARGUMENT;
        if (rc != 0)
            return NVXNU_UVMC_ERROR;
        return NVXNU_UVMC_OK;
    }
    if (selector == NVXNU_UVM_SELECTOR_MMAP || selector == NVXNU_UVM_SELECTOR_MUNMAP) {
        unsigned int want = selector == NVXNU_UVM_SELECTOR_MMAP ? 4 : 2;

        if (nin != want || nout != 1 || !in || !out)
            return NVXNU_UVMC_BAD_ARGUMENT;
        if (selector == NVXNU_UVM_SELECTOR_MMAP && in[2] > 0xffffffffull)
            return NVXNU_UVMC_BAD_ARGUMENT;
        out[0] = (unsigned long long)(selector == NVXNU_UVM_SELECTOR_MMAP
                     ? nvxnu_uvm_mmap(c->file, in[0], in[1], (unsigned int)in[2], in[3])
                     : nvxnu_uvm_munmap(c->file, in[0], in[1]));
        return NVXNU_UVMC_OK;
    }
    if (selector == NVXNU_UVM_SELECTOR_FAULT) {
        if (nin != 2 || nout != 1 || !in || !out || in[1] > 1)
            return NVXNU_UVMC_BAD_ARGUMENT;
        out[0] = (unsigned long long)nvxnu_uvm_fault(c->file, in[0], (int)in[1]);
        return NVXNU_UVMC_OK;
    }
    /* native/uvm_fd.c: IOConnectCallScalarMethod(conn, cmd, &arg, 1, &out, &n) with n == 1 */
    if (nin != 1 || nout != 1 || !in || !out)
        return NVXNU_UVMC_BAD_ARGUMENT;
    if (__atomic_load_n(&c->fd, __ATOMIC_ACQUIRE) == -2)
        return NVXNU_UVMC_BUSY;
    out[0] = (unsigned long long)(long long)nvxnu_uvm_ioctl(c->file, selector, in[0]);
    return NVXNU_UVMC_OK;
}
