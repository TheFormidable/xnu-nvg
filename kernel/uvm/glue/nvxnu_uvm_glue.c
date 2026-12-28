/*
 * K-UVM tramo U2 (kernel/docs/K-UVM-nvgrm.md §3.A.2 and §7): the UVM backend of NVGRM with nvidia-uvm linked in
 * (kernel/k1/build_kext.sh --uvm). It replaces kernel/xnu/src/nvxnu_uvm_absent.c and joins three things:
 *
 * - NVGRM (kernel/xnu): calls nvxnu_uvm_layer_init/exit at module start and stop, nvxnu_uvm_start/stop when it
 *   publishes /dev/nvidia-uvm, and the file calls from the XnuNvgUVM user client (include/nvxnu_uvm.h).
 * - NVIDIA's nvidia-uvm and nv_uvm_interface.c (MIT, unmodified), compiled against ukc.
 * - ukc (kernel/uvm/ukc), our Linux compatibility layer, which this file starts before nv_uvm_init and stops after
 *   nv_uvm_exit.
 *
 * It also gives nv_uvm_interface.c the one call of nv-pci.c it needs, nvidia_dev_get_pci_info: NVGRM finds the GPU and
 * its DMA window (src/nvxnu_device.c, nvxnu_uvm_gpu_dma), and this file wraps that GPU's IOPCIDevice as a struct pci_dev,
 * once per GPU, so UVM's dma_map_page and dma_alloc_coherent go through the same DMA view the RM maps through.
 *
 * Every user call runs in the calling thread, bracketed by ukc_task_enter_user: current is a task with the calling
 * process's mm and credentials, as an ioctl on Linux runs in the caller.
 *
 * Built with nvidia.ko's flags against ukc (kernel/uvm/ukc/build_uvm_ukc.sh). SPDX-License-Identifier: GPL-3.0-only
 */
#include "os-interface.h"
#include "nv-linux.h"
#include "nv-pci.h"
#include "nv-proto.h"
#include "ukc_internal.h"
#include "nvxnu_uvm.h"

static dev_t g_uvm_dev;          /* nvidia-uvm's primary minor, once uvm_init registered it */
static bool g_uvm_running;

/* --- nvidia.ko's side: ukc around nv_uvm_init and nv_uvm_exit ------------------------------------------------- */

int nvxnu_uvm_layer_init(void)
{
    int rc = ukc_init();

    if (rc != 0)
        return rc;
    rc = nv_uvm_init();
    if (rc != 0)
        ukc_exit();
    return rc;
}

static LIST_HEAD(g_gpus);         /* wrapped GPUs, under g_gpus_lock */
static DEFINE_MUTEX(g_gpus_lock);

struct glue_gpu {
    struct list_head link;
    void *os_device;
    struct pci_dev *pci_dev;
};

void nvxnu_uvm_layer_exit(void)
{
    struct glue_gpu *g, *n;

    nv_uvm_exit();
    mutex_lock(&g_gpus_lock);
    list_for_each_entry_safe(g, n, &g_gpus, link) {
        list_del(&g->link);
        ukc_pci_dev_unwrap(g->pci_dev);
        kfree(g);
    }
    mutex_unlock(&g_gpus_lock);
    ukc_exit();
}

/* --- nv-pci.c: nvidia_dev_get_pci_info ------------------------------------------------------------------------ */

/* A BAR's flags as Linux keeps them in pci_resource_flags: the resource type plus the BAR register's own low bits,
 * which nv_bar_index_to_os_bar_index reads to step over the upper half of a 64-bit BAR. */
static unsigned long bar_flags(unsigned int f)
{
    unsigned long r;

    if (f & NVXNU_BAR_IO)
        return IORESOURCE_IO | PCI_BASE_ADDRESS_SPACE_IO;
    r = IORESOURCE_MEM;
    if (f & NVXNU_BAR_64)
        r |= IORESOURCE_MEM_64 | PCI_BASE_ADDRESS_MEM_TYPE_64;
    if (f & NVXNU_BAR_PREFETCH)
        r |= IORESOURCE_PREFETCH | PCI_BASE_ADDRESS_MEM_PREFETCH;
    return r;
}

static struct pci_dev *wrap_gpu(void *os_device, u64 dma_limit)
{
    struct nvxnu_pci_info pi;
    struct ukc_pci_info info;
    struct glue_gpu *g;
    int i;

    list_for_each_entry(g, &g_gpus, link)
        if (g->os_device == os_device)
            return g->pci_dev;
    if (nvxnu_kpi_pci_info(os_device, &pi) != 0)
        return NULL;
    memset(&info, 0, sizeof(info));
    info.domain = pi.domain;
    info.bus = pi.bus;
    info.slot = pi.slot;
    info.function = pi.function;
    info.vendor = pi.vendor;
    info.device = pi.device;
    info.subsystem_vendor = pi.subsystem_vendor;
    info.subsystem_device = pi.subsystem_device;
    info.class_code = pi.class_code;
    info.dma_mask = dma_limit;
    for (i = 0; i < 6; i++) {
        info.bar_start[i] = pi.bar[i].phys;
        info.bar_size[i] = pi.bar[i].size;
        info.bar_flags[i] = pi.bar[i].size ? bar_flags(pi.bar[i].flags) : 0;
    }
    g = kzalloc(sizeof(*g), GFP_KERNEL);
    if (g == NULL)
        return NULL;
    g->os_device = os_device;
    g->pci_dev = ukc_pci_dev_wrap(os_device, &info);
    if (g->pci_dev == NULL) {
        kfree(g);
        return NULL;
    }
    list_add_tail(&g->link, &g_gpus);
    return g->pci_dev;
}

int nvidia_dev_get_pci_info(const NvU8 *uuid, struct pci_dev **pci_dev_out, NvU64 *dma_start, NvU64 *dma_limit)
{
    struct pci_dev *pdev;
    void *os_device = NULL;
    unsigned long long start = 0, limit = 0;
    int rc = nvxnu_uvm_gpu_dma(uuid, &os_device, &start, &limit);

    if (rc != 0)
        return rc;
    mutex_lock(&g_gpus_lock);
    pdev = wrap_gpu(os_device, limit);
    /* The RM sets the GPU's DMA width when it initialises it (nv_set_dma_address_size), after the first wrap may
     * have happened: the mask follows the window, as nvidia.ko's dma_set_mask on the same struct device. */
    if (pdev != NULL && dma_set_mask_and_coherent(&pdev->dev, limit) != 0)
        pdev = NULL;
    mutex_unlock(&g_gpus_lock);
    if (pdev == NULL)
        return -ENOMEM;
    *pci_dev_out = pdev;
    *dma_start = start;
    *dma_limit = limit;
    return 0;
}

/* --- nvidia-uvm: module and file ------------------------------------------------------------------------------- */

int nvxnu_uvm_start(void)
{
    int rc;

    if (g_uvm_running)
        return 0;
    rc = ukc_module_init();   /* uvm_init */
    if (rc != 0)
        return rc;
    rc = ukc_chrdev_lookup("nvidia-uvm", 0, &g_uvm_dev);  /* NVIDIA_UVM_PRIMARY_MINOR_NUMBER */
    if (rc != 0) {
        ukc_module_exit();
        return rc;
    }
    g_uvm_running = true;
    return 0;
}

void nvxnu_uvm_stop(void)
{
    if (!g_uvm_running)
        return;
    g_uvm_running = false;
    ukc_module_exit();        /* uvm_exit */
}

/* The calling process, as ukc names it: the proc pointer (stable while the process lives) and its pid. */
static void *caller(unsigned int *pid)
{
    void *proc = nvxnu_kpi_proc_ref();

    if (proc == NULL)
        return NULL;
    *pid = nvxnu_kpi_proc_pid(proc);
    nvxnu_kpi_proc_rele(proc);
    return proc;
}

static int enter_caller(void)
{
    unsigned int pid = 0;
    void *proc = caller(&pid);

    if (proc == NULL)
        return -ESRCH;
    return ukc_task_enter_user(proc, pid, nvxnu_kpi_euid());
}

void *nvxnu_uvm_open(int *err)
{
    struct file *f;
    int rc;

    if (!g_uvm_running) {
        *err = -ENODEV;
        return NULL;
    }
    rc = enter_caller();
    if (rc != 0) {
        *err = rc;
        return NULL;
    }
    f = ukc_file_open(g_uvm_dev, err);   /* uvm_open */
    ukc_task_exit_user();
    return f;
}

/* task: the owning task the user client was opened for. SET_FD is a call that task makes itself, so the calling
 * process is the same one, and it is the identity ukc already uses for the caller's mm and for fget. */
int nvxnu_uvm_bind_fd(void *file, void *task, int fd)
{
    unsigned int pid = 0;
    void *proc = caller(&pid);

    (void)task;
    if (proc == NULL)
        return -ESRCH;
    return ukc_file_bind_fd(file, proc, fd);
}

long nvxnu_uvm_ioctl(void *file, unsigned int cmd, unsigned long long uaddr)
{
    long rc = enter_caller();

    if (rc != 0)
        return rc;
    rc = ukc_file_ioctl(file, cmd, (unsigned long)uaddr);  /* uvm_unlocked_ioctl */
    ukc_task_exit_user();
    return rc;
}

long nvxnu_uvm_mmap(void *file, unsigned long long addr, unsigned long long len, unsigned int prot,
                    unsigned long long offset)
{
    long rc;

    if ((offset & (PAGE_SIZE - 1)) != 0)
        return -EINVAL;
    rc = enter_caller();
    if (rc != 0)
        return rc;
    rc = ukc_file_mmap(file, (unsigned long)addr, (unsigned long)len, (unsigned long)(offset >> PAGE_SHIFT),
                       (int)(prot & ~NVXNU_UVM_MMAP_RESERVED),
                       (prot & NVXNU_UVM_MMAP_RESERVED) ? UKC_MMAP_RESERVED : 0);   /* uvm_mmap */
    ukc_task_exit_user();
    return rc;
}

long nvxnu_uvm_munmap(void *file, unsigned long long addr, unsigned long long len)
{
    long rc = enter_caller();

    if (rc != 0)
        return rc;
    rc = ukc_file_munmap(file, (unsigned long)addr, (unsigned long)len);
    ukc_task_exit_user();
    return rc;
}

long nvxnu_uvm_fault(void *file, unsigned long long addr, int write)
{
    long rc = enter_caller();

    if (rc != 0)
        return rc;
    rc = ukc_file_fault(file, (unsigned long)addr, write);   /* the VMA's fault handler: uvm_vm_fault */
    ukc_task_exit_user();
    return rc;
}

/* The last reference: on Linux the final fput, which may run in any task (process exit included), so no caller mm. */
void nvxnu_uvm_release(void *file)
{
    ukc_file_release(file);
}
