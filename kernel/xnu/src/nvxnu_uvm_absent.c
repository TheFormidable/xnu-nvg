/*
 * K-UVM: the UVM backend of a kext built without nvidia-uvm (kernel/k1/build_kext.sh without --uvm). Linux with
 * nvidia.ko and without nvidia-uvm.ko: there is no /dev/nvidia-uvm. uvm_init is not there to run, so nvxnu_uvm_start
 * says -ENODEV and the XnuNvgUVM service is never published (kpi/nvxnu_uvm_service.cpp); native/uvm_fd.c then finds no
 * service and the guest's open of /dev/nvidia-uvm fails with ENODEV, and cuInit with its real error.
 *
 * The file operations below are unreachable without the service; they still answer as a missing device, never as a
 * working one. With --uvm, kernel/uvm/glue/nvxnu_uvm_glue.c and NVIDIA's nv_uvm_interface.c take this file's place.
 *
 * nvidia.ko's own UVM hooks answer as nvidia.ko built without NV_UVM_ENABLE: nv.c then never asks UVM in its ISR,
 * nv_schedule_uvm_drain_p2p is NV_ERR_NOT_SUPPORTED, and nv_uvm_interface.c's nv_uvm_suspend/resume are NV_OK.
 */
#include "nvstatus.h"
#include "nvxnu_uvm.h"

#define UVM_ABSENT_ENODEV 19

int  nvxnu_uvm_layer_init(void) { return 0; }
void nvxnu_uvm_layer_exit(void) { }

unsigned int nv_uvm_event_interrupt(const unsigned char *uuid)
{
    (void)uuid;
    return NV_ERR_NO_INTR_PENDING;  /* not UVM's: there is no UVM */
}

unsigned int nv_uvm_drain_P2P(const unsigned char *uuid)
{
    (void)uuid;
    return NV_ERR_NOT_SUPPORTED;
}

unsigned int nv_uvm_resume_P2P(const unsigned char *uuid)
{
    (void)uuid;
    return NV_ERR_NOT_SUPPORTED;
}

/* vgpu_events.c calls these around a suspend; with no UVM there is nothing to quiesce. */
unsigned int nv_uvm_suspend(void) { return NV_OK; }
unsigned int nv_uvm_resume(void) { return NV_OK; }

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
