#ifndef NVG_UVM_FD_H
#define NVG_UVM_FD_H
/* /dev/nvidia-uvm for the Linux CUDA driver. Each open is one connection to
 * NVGUVM.kext, ABI 2 (the reference driver: kexts/NVGUVM/nvguvm_abi.h), which
 * runs NVIDIA's own nvidia-uvm: an ioctl is passed through with its command
 * and the address of its parameters in this process (nvidia-uvm copies them in
 * and out itself), and its answer is nvidia-uvm's Linux return value. Without
 * the kext, open fails with ENODEV, as before it existed. Errors are Linux
 * errno values. Tokens are process-local. */
#include <stddef.h>
#include <stdint.h>

#define NVG_UVM_INITIALIZE          0x30000001u
#define NVG_UVM_DEINITIALIZE        0x30000002u
#define NVG_UVM_PAGEABLE_MEM_ACCESS 39u
#define NVG_UVM_TOOLS_INIT_EVENT_TRACKER    56u
#define NVG_UVM_MM_INITIALIZE       75u
#define NVG_UVM_TOOLS_INIT_EVENT_TRACKER_V2 76u
#define NVG_UVM_NV_OK                    0x00000000u
#define NVG_UVM_NV_ERR_INVALID_ARGUMENT  0x0000001fu   /* nvstatuscodes.h */
/* Each connection's descriptor number in the kext's per-process table (its
 * SET_FD): base + connection slot. A guest uvmFd is rewritten to it. */
#define NVG_UVM_KERNEL_FD_BASE 0x10000

/* Transport: open, bind and call return 0 or a Linux errno. call stores the
 * ioctl's own return value (0 or a negative errno) in *ret. */
struct nvg_uvm_ops {
    int  (*open)(void *context,uintptr_t *cookie);
    int  (*bind)(void *context,uintptr_t cookie,int kernel_fd);
    int  (*call)(void *context,uintptr_t cookie,uint32_t cmd,uint64_t arg,long *ret);
    void (*close)(void *context,uintptr_t cookie);
    /* Linux's mmap(addr,len,prot,MAP_SHARED|MAP_FIXED,uvm_fd,offset) and the munmap of exactly that range, answered
     * by uvm_mmap in the kext; *ret is 0 or a negative errno. NULL: the kernel offers no mmap (ENODEV, as a char device
     * without one). */
    int  (*mmap)(void *context,uintptr_t cookie,uint64_t addr,uint64_t len,uint32_t prot,uint64_t off,long *ret);
    int  (*munmap)(void *context,uintptr_t cookie,uint64_t addr,uint64_t len,long *ret);
    /* The page fault of a managed mapping (nvidia-uvm's uvm_vm_fault in the kext) for an address the process touched;
     * *ret is 0 (retry the access) or a negative errno. NULL: the kernel serves no faults, so only mappings whose
     * pages are there at once (semaphore pools) exist. */
    int  (*fault)(void *context,uintptr_t cookie,uint64_t addr,int write,long *ret);
};
/* Tests only, before the first open: replaces the native transport. */
int nvg_uvm_set_ops(const struct nvg_uvm_ops *ops,void *context);
int nvg_uvm_open(int flags,uint32_t *token);
int nvg_uvm_dup(uint32_t token,uint32_t *out);
int nvg_uvm_close(uint32_t token);
/* The kext's number for the connection of token (NVG_UVM_KERNEL_FD_BASE + slot). */
int nvg_uvm_kernel_fd(uint32_t token,int32_t *out);
/* Each open connection's serial (unique in the process, never reused); 0 for none. nvg_uvm_serial_live and
 * nvg_uvm_any_initialized take no lock, so the RM descriptor layer (vfd.c) may ask them under its own. */
int nvg_uvm_serial(uint32_t token,uint64_t *serial);
int nvg_uvm_serial_live(uint64_t serial);
/* UVM_INITIALIZE succeeded (rmStatus NV_OK) on the connection of token: it has a UVM VA space. */
void nvg_uvm_note_initialized(uint32_t token);
int nvg_uvm_any_initialized(void);
/* An ioctl whose parameters guest_entry.c copies to translate or observe: their size, and the offsets (-1 for none) of
 * a uvmFd, an RM client, an RM object of kind object_kind (vfd.h NVG_UVM_OBJ_*), a handle that must be 0 (no MIG
 * partition here) and the rmStatus. 0, or -1 for a command passed through as it is. */
struct nvg_uvm_xlat {uint32_t size;int32_t fd,client,object,zero,status;int object_kind;};
int nvg_uvm_xlat(uint32_t cmd,struct nvg_uvm_xlat *out);
#define NVG_UVM_REGISTER_GPU_VASPACE   25u
#define NVG_UVM_UNREGISTER_GPU_VASPACE 26u
#define NVG_UVM_REGISTER_CHANNEL       27u
#define NVG_UVM_UNREGISTER_CHANNEL     28u
#define NVG_UVM_MAP_EXTERNAL_ALLOCATION 33u
#define NVG_UVM_REGISTER_GPU           37u
#define NVG_UVM_ALLOC_DEVICE_P2P       78u
/* arg: the address of the parameters in this process. 0, or the errno of the
 * transport or of a negative ioctl return. */
int nvg_uvm_call(uint32_t token,uint32_t cmd,void *arg);
/* mmap of the uvm fd of token at addr (MAP_SHARED|MAP_FIXED, offset == addr as uvm_mmap requires). addr must be free:
 * the caller unmapped what the process held there. The range is remembered for nvg_uvm_munmap_range. 0 or errno. */
int nvg_uvm_mmap(uint32_t token,uint64_t addr,uint64_t len,uint32_t prot,uint64_t off);
/* The same for a mapping whose pages come by faults (managed memory), for the kernel that serves them: [addr,addr+len)
 * is, and stays, an inaccessible reservation of the process, and the kernel puts single pages over it and takes them
 * away. The process's SIGSEGV/SIGBUS handlers are chained behind one that sends a fault inside such a range to the
 * kernel (nvg_uvm_fault) and retries the access. ENODEV when the kernel serves no faults. */
int nvg_uvm_mmap_faulting(uint32_t token,uint64_t addr,uint64_t len,uint32_t prot,uint64_t off);
/* A fault at addr: -1 when addr is in no faulting mapping (not ours), 0 when the kernel served it, or its errno. */
int nvg_uvm_fault(uint64_t addr,int write);
/* munmap of [addr,addr+len) for the ranges nvg_uvm_mmap made: -1 when none overlaps (not a UVM mapping), 0 when each
 * one inside was unmapped by the kext, or EINVAL when one is only partly covered (the kext unmaps whole mappings).
 * Pieces of the request outside every UVM range are left to the caller: *rest gets their count, rest_base/rest_len
 * (up to 8) where they are. */
int nvg_uvm_munmap_range(uint64_t addr,uint64_t len,uint64_t *rest_base,uint64_t *rest_len,int *rest);
#endif
