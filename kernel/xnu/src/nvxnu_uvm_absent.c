/*
 * K-UVM: the UVM backend while nvidia-uvm is not in the kext yet (before tramo U2). Linux with nvidia.ko and without
 * nvidia-uvm.ko: there is no /dev/nvidia-uvm. uvm_init is not there to run, so nvxnu_uvm_start says -ENODEV and the
 * XnuNvgUVM service is never published (kpi/nvxnu_uvm_service.cpp); native/uvm_fd.c then finds no service and the
 * guest's open of /dev/nvidia-uvm fails with ENODEV, and cuInit with its real error.
 *
 * The file operations below are unreachable without the service; they still answer as a missing device, never as a
 * working one. U2 replaces this file with the nvidia-uvm glue (kernel/docs/K-UVM-nvgrm.md §3.A.2) and deletes it.
 */
#include "nvxnu_uvm.h"

#define UVM_ABSENT_ENODEV 19

int nvxnu_uvm_start(void) { return -UVM_ABSENT_ENODEV; }
void nvxnu_uvm_stop(void) { }

void *nvxnu_uvm_open(int *err)
{
    *err = -UVM_ABSENT_ENODEV;
    return 0;
}

int nvxnu_uvm_bind_fd(void *file, void *task, int fd)
{
    (void)file; (void)task; (void)fd;
    return -UVM_ABSENT_ENODEV;
}

long nvxnu_uvm_ioctl(void *file, unsigned int cmd, unsigned long long uaddr)
{
    (void)file; (void)cmd; (void)uaddr;
    return -UVM_ABSENT_ENODEV;
}

void nvxnu_uvm_release(void *file) { (void)file; }
