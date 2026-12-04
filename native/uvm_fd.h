#ifndef NVG_UVM_FD_H
#define NVG_UVM_FD_H
/* /dev/nvidia-uvm for the Linux CUDA driver. Each open is one connection to
 * NVGUVM.kext (nvidia-macos-driver: kexts/NVGUVM/nvguvm_abi.h): the ioctl
 * command is the selector, the parameter structure goes in and comes back at
 * exactly its size. Without the kext, open fails with ENODEV, as before it
 * existed. Errors are Linux errno values. Tokens are process-local. */
#include <stddef.h>
#include <stdint.h>

#define NVG_UVM_INITIALIZE          0x30000001u
#define NVG_UVM_DEINITIALIZE        0x30000002u
#define NVG_UVM_PAGEABLE_MEM_ACCESS 39u
#define NVG_UVM_MM_INITIALIZE       75u
#define NVG_UVM_NV_OK                    0x00000000u
#define NVG_UVM_NV_ERR_INVALID_ARGUMENT  0x0000001fu   /* nvstatuscodes.h */

/* Transport: open returns 0 or a Linux errno; call returns 0 when the ioctl
 * returned 0 (status in the structure's rmStatus), or a Linux errno. */
struct nvg_uvm_ops {
    int  (*open)(void *context,uintptr_t *cookie);
    int  (*call)(void *context,uintptr_t cookie,uint32_t cmd,void *params,size_t size);
    void (*close)(void *context,uintptr_t cookie);
};
/* Tests only, before the first open: replaces the native transport. */
int nvg_uvm_set_ops(const struct nvg_uvm_ops *ops,void *context);
/* Size of the parameter structure of a routed ioctl, or -1 for one that is not
 * routed (the Linux driver answers those with EINVAL). */
long nvg_uvm_param_size(unsigned long cmd);
int nvg_uvm_open(int flags,uint32_t *token);
int nvg_uvm_dup(uint32_t token,uint32_t *out);
int nvg_uvm_close(uint32_t token);
/* params points to a host copy of exactly nvg_uvm_param_size(cmd) bytes. */
int nvg_uvm_call(uint32_t token,uint32_t cmd,void *params,size_t size);
#endif
