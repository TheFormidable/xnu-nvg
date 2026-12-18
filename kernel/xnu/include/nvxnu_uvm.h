/*
 * XNU layer for NVIDIA's RM, K-UVM tramo U3 (kernel/docs/K-UVM-nvgrm.md §3.A.3 and §6): /dev/nvidia-uvm over NVGRM.
 *
 * Two halves meet here, so neither depends on the other's headers:
 *
 * 1. The UVM backend (U2): NVIDIA's nvidia-uvm (MIT, kernel-open/nvidia-uvm, unmodified) running on our own Linux
 *    compatibility layer. These are its module and file operations, as Linux's uvm_init/uvm_exit and the
 *    file_operations of /dev/nvidia-uvm. Until U2 links nvidia-uvm into the kext, src/nvxnu_uvm_absent.c answers
 *    them as a kernel without the module (-NVXNU_ENODEV), and the XnuNvgUVM service is never published.
 *
 * 2. The connection core (src/nvxnu_uvm_conn.c): what one XnuNvgUVM user-client connection does with a call, in plain
 *    C so the host can test the contract without IOKit or a GPU (host/test_uvm_conn.c). Locking and the close/in-flight
 *    rules are the IOKit side's (kpi/nvxnu_uvm_service.cpp), as for XnuNvgRMT.
 *
 * Errors are Linux errnos, negative, as nvidia-uvm returns them; the user client passes them through unchanged.
 */
#ifndef NVXNU_UVM_H
#define NVXNU_UVM_H

/* Plain C types only, as nvxnu_glue.h: the IOKit side and the NVIDIA side both include it. */

#ifdef __cplusplus
extern "C" {
#endif

/* --- the UVM backend (U2) ------------------------------------------------------------------------------------- */

/* nvidia.ko's own side of UVM (nv_uvm_interface.c: nv_uvm_init/nv_uvm_exit), with ukc started before it and stopped
 * after it. nvxnu_module_start/stop call these where nvidia_init_module/nvidia_exit_module call nv_uvm_init/exit.
 * Thread context. 0 or a negative errno. */
int  nvxnu_uvm_layer_init(void);
void nvxnu_uvm_layer_exit(void);

/* NVIDIA's names, from kernel-open/nvidia/nv_uvm_interface.c (MIT, unmodified) when nvidia-uvm is linked, else from
 * src/nvxnu_uvm_absent.c as a kernel built without NV_UVM_ENABLE answers. The return values are NV_STATUS. */
unsigned int nv_uvm_event_interrupt(const unsigned char *uuid);  /* the GPU's interrupt, before rm_isr */
unsigned int nv_uvm_drain_P2P(const unsigned char *uuid);
unsigned int nv_uvm_resume_P2P(const unsigned char *uuid);

/* nvidia_dev_get_pci_info's NVGRM half (src/nvxnu_device.c): the listed GPU with this UUID, as nv-pci.c reads it
 * from nvl: its IOPCIDevice (the DMA device the RM maps through) and its DMA window. 0 or -ENODEV. The ukc half wraps
 * the device as a struct pci_dev (kernel/uvm/glue/nvxnu_uvm_glue.c). */
int  nvxnu_uvm_gpu_dma(const unsigned char *uuid, void **os_device, unsigned long long *dma_start,
                       unsigned long long *dma_limit);

int  nvxnu_uvm_start(void);   /* uvm_init, once the RM module runs and a GPU was probed: 0 or a negative errno */
void nvxnu_uvm_stop(void);    /* uvm_exit, after every connection closed and before the RM module stops */

/* One open of /dev/nvidia-uvm (uvm_open): a handle for the calls below, or 0 with *err a negative errno. */
void *nvxnu_uvm_open(int *err);
/* The descriptor number the opening process gave this open, so UVM_MM_INITIALIZE.uvmFd and UVM_TOOLS_*.uvmFd find
 * it (Linux's fget in the caller's task). task is the owning task_t. 0, or a negative errno. */
int  nvxnu_uvm_bind_fd(void *file, void *task, int fd);
/* uvm_unlocked_ioctl in the calling thread, whose task owns uaddr: nvidia-uvm copies in and out itself
 * (copy_from_user/copy_to_user). Its return value: 0 or a negative errno. */
long nvxnu_uvm_ioctl(void *file, unsigned int cmd, unsigned long long uaddr);
void nvxnu_uvm_release(void *file);  /* uvm_release: the last reference, no call in flight */
/* uvm_mmap in the calling task: Linux's mmap(addr, len, prot, MAP_SHARED|MAP_FIXED, uvm_fd, offset), the way libcuda
 * gives the CPU its view of a UVM semaphore pool. addr must be free in the task (the caller unmapped it). 0 or a
 * negative errno. */
long nvxnu_uvm_mmap(void *file, unsigned long long addr, unsigned long long len, unsigned int prot,
                    unsigned long long offset);
/* prot may carry NVXNU_UVM_MMAP_RESERVED: [addr, addr+len) is, and stays, an inaccessible reservation of the task.
 * Only then is a mapping kept whose pages come by faults (managed memory); a semaphore pool still needs addr free. */
#define NVXNU_UVM_MMAP_RESERVED 0x100u
/* The calling task touched addr in a managed mapping it made with nvxnu_uvm_mmap: the page fault nvidia-uvm serves on
 * Linux (uvm_vm_fault). write: the access was a write. 0 (the access can be retried) or a negative errno. */
long nvxnu_uvm_fault(void *file, unsigned long long addr, int write);
/* munmap of exactly a range nvxnu_uvm_mmap mapped: the vma's close, as Linux. 0 or a negative errno. */
long nvxnu_uvm_munmap(void *file, unsigned long long addr, unsigned long long len);

/* --- the connection core ------------------------------------------------------------------------------------- */

#define NVXNU_UVM_ABI           2u            /* the XnuNvgUVMABI property; 2 adds MMAP and MUNMAP */
/* The XnuNvgUVMFault property, 1: FAULT and NVXNU_UVM_MMAP_RESERVED exist. A property of its own, not a new ABI
 * number, because runtimes already installed refuse an ABI above the one they know. */
#define NVXNU_UVM_FAULT_LEVEL   1u
#define NVXNU_UVM_SELECTOR_SET_FD 0xFFFF0001u /* native/uvm_fd.c, NVGUVM_SELECTOR_SET_FD */
#define NVXNU_UVM_SELECTOR_MMAP   0xFFFF0002u /* in: addr, len, prot, offset; out: 0 or -errno */
#define NVXNU_UVM_SELECTOR_MUNMAP 0xFFFF0003u /* in: addr, len; out: 0 or -errno */
#define NVXNU_UVM_SELECTOR_FAULT  0xFFFF0004u /* XnuNvgUVMFault 1. in: addr, write (0 or 1); out: 0 or -errno */

struct nvxnu_uvm_conn {
    void *file;     /* nvxnu_uvm_open's handle; 0 once released */
    void *task;     /* the owning task */
    int   fd;       /* the descriptor the process gave this open, -1 until SET_FD */
};

/* Transport outcome of one call, for the IOKit side to turn into an IOReturn. A UVM error is not a transport error:
 * it is NVXNU_UVMC_OK with the errno in out. */
enum nvxnu_uvmc_status {
    NVXNU_UVMC_OK = 0,
    NVXNU_UVMC_BAD_ARGUMENT,   /* wrong scalar counts for the selector: kIOReturnBadArgument */
    NVXNU_UVMC_NOT_OPEN,       /* the connection has no open file: kIOReturnNotOpen */
    NVXNU_UVMC_BUSY,           /* SET_FD a second time, or the fd is bound already: kIOReturnBusy (EBUSY) */
    NVXNU_UVMC_NO_MEMORY,      /* SET_FD could not record the fd: kIOReturnNoMemory (ENOMEM) */
    NVXNU_UVMC_ERROR,          /* SET_FD failed otherwise: kIOReturnError (EIO) */
};

int  nvxnu_uvm_conn_open(struct nvxnu_uvm_conn *c, void *task);  /* 0 or a negative errno */
void nvxnu_uvm_conn_close(struct nvxnu_uvm_conn *c);              /* no call in flight; idempotent */
/* One externalMethod call: selector and scalars as IOKit gives them. On NVXNU_UVMC_OK, *out holds the call's result
 * (0 or a negative Linux errno, as a two's-complement unsigned long long). */
enum nvxnu_uvmc_status nvxnu_uvm_conn_call(struct nvxnu_uvm_conn *c, unsigned int selector, const unsigned long long *in,
                                           unsigned int nin, unsigned long long *out, unsigned int nout);

#ifdef __cplusplus
}
#endif

#endif
