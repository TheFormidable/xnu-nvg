#ifndef NVG_UVM_FD_H
#define NVG_UVM_FD_H
/* /dev/nvidia-uvm for the Linux CUDA driver. Each open is one connection to
 * NVGUVM.kext, ABI 2 (nvidia-macos-driver: kexts/NVGUVM/nvguvm_abi.h), which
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
};
/* Tests only, before the first open: replaces the native transport. */
int nvg_uvm_set_ops(const struct nvg_uvm_ops *ops,void *context);
/* An ioctl whose parameters name a UVM descriptor (uvmFd): their size and the
 * field's offset. 0 for those, -1 for every other command. */
int nvg_uvm_fd_param(uint32_t cmd,size_t *size,size_t *fd_offset);
int nvg_uvm_open(int flags,uint32_t *token);
int nvg_uvm_dup(uint32_t token,uint32_t *out);
int nvg_uvm_close(uint32_t token);
/* The kext's number for the connection of token (NVG_UVM_KERNEL_FD_BASE + slot). */
int nvg_uvm_kernel_fd(uint32_t token,int32_t *out);
/* arg: the address of the parameters in this process. 0, or the errno of the
 * transport or of a negative ioctl return. */
int nvg_uvm_call(uint32_t token,uint32_t cmd,void *arg);
#endif
