/*
 * XNU layer for NVIDIA's RM (K0f): the module's and each GPU's life, from the kext's start to its stop.
 * Linux: kernel-open/nvidia/nv.c (nvidia_init_module, nv_start_device, nv_open_device, nv_stop_device, nvidia_isr)
 * and nv-pci.c (nv_pci_probe_body, nv_pci_remove_helper). The behaviour is observed, not copied: same rm_* calls,
 * same order, same failure unwinding, with what macOS lacks said where it is skipped.
 *
 * What differs from Linux, on purpose:
 * - No request_mem_region: IOKit gives the matched IOPCIDevice to one driver, and nothing else maps BAR0 through it.
 * - The minor number is taken before rm_init_private_state, not after, so nv_get_dev_minor is right from the start.
 * - No BAR resizing (nv_resize_pcie_bars) and no ATS/SVA: the firmware (OpenCore) sizes the BARs on a Mac, and
 *   macOS has no SVA. One MSI vector, no MSI-X yet (K1 measures whether the RM needs more).
 * - primary_vga: Linux trusts the firmware's ROM-shadow flag; here the GPU is primary when the boot console's
 *   framebuffer lies inside one of its BARs, which is how Linux's VGA arbiter picks the default device on EFI.
 * - The interrupt is masked and the bottom-half queue drained before the vector is released, not after.
 * - No per-device registry strings yet (NVreg_RegistryDwordsPerDevice): their only source would be boot-args (K1).
 * - FLR is not offered: macOS gives a kext no PCIe function reset, so a requested FLR is logged and dropped.
 *
 * K-UVM U2 (kernel/docs/K-UVM-nvgrm.md §7): what nv.c and nv-pci.c give nv_uvm_interface.c on Linux lives here too:
 * nv_uvm_init/exit at module start and stop (through nvxnu_uvm_layer_init/exit, which start ukc around them), UVM's
 * top half before rm_isr, the three nv_schedule_uvm_*, find_uuid and the nvidia_dev_*_uuid calls, nv_ats_supported.
 */
#include "os-interface.h"
#include "nv.h"
#include "nv-reg.h"
#include "nv-gpu-info.h"  /* NV_MAX_GPUS */
#include "nvxnu_internal.h"
#include "nvxnu_state.h"
#include "nvxnu_glue.h"
#include "nvxnu_uvm.h"
#include "nvxnu_bar1_auto.h"  /* nvxnu_bar1_console_range */

extern NvU32 NVreg_GpuInitOnProbe;  /* nv-reg.h table, defined in nvxnu_registry.c */
extern NvU32 NVreg_EnableNUMA;
extern NvU32 NVreg_ExcludeAllGpus;
extern char *NVreg_ExcludedGpus;
extern char *NVreg_GpuBlacklist;

static void *devices_lock;            /* semaphore of 1: LOCK_NV_LINUX_DEVICES */
static NvU8  minor_used[NVXNU_MINOR_CONTROL];
static NvS32 num_probed_nv_devices;
static NvS32 num_nv_devices;
static NvBool module_ready;

/* nv.c: at least one probed GPU does (does not) support ATS. Read by nv_uvm_interface.c (nvUvmInterfaceSessionCreate). */
NvBool nv_ats_supported;
NvBool nv_non_ats_device_present;
/* nv.c's cache of alternate RM stacks. rm_is_altstack_in_use() is false on x86_64, so nv-linux.h's
 * nv_kmem_cache_alloc_stack never reads it and every stack is NULL, as in the rest of this layer. */
void *nvidia_stack_t_cache;

void nvxnu_modeset_suspend(NvU32 gpu_id);
void nvxnu_modeset_resume(NvU32 gpu_id);
NvU64 nvxnu_tmpf_written(void);
static void devices_take(void) { (void)os_acquire_semaphore(devices_lock); }
static void devices_drop(void) { (void)os_release_semaphore(devices_lock); }

/* --- module ------------------------------------------------------------------------------------------------- */

/* nv_lock_init_locks / nv_lock_destroy_locks: the OS locks, then the RM's event locks. */
static NvBool lock_init_locks(nvxnu_gpu_t *g)
{
    g->ldata_lock = os_alloc_semaphore(1);
    g->usage_count = 0;
    if (g->ldata_lock == NULL)
        return NV_FALSE;
    if (!rm_init_event_locks(NULL, &g->nv))
        return NV_FALSE;
    g->locks_ready = NV_TRUE;
    return NV_TRUE;
}

static void lock_destroy_locks(nvxnu_gpu_t *g)
{
    if (g->locks_ready)
        rm_destroy_event_locks(NULL, &g->nv);
    g->locks_ready = NV_FALSE;
    if (g->ldata_lock != NULL)
        os_free_semaphore(g->ldata_lock);
    g->ldata_lock = NULL;
}

int nvxnu_module_start(void)
{
    nvxnu_gpu_t *ctl = nvxnu_ctl_gpu();

    if (module_ready)
        return 0;
    if (nvxnu_layer_init() != 0)  /* logging, memory, the global work queue, the capability root */
        return -1;
    devices_lock = os_alloc_semaphore(1);
    if (devices_lock == NULL)
        goto layer_exit;

    if (!rm_init_rm(NULL)) {  /* reads the registry through os_registry_init */
        nv_printf(NV_DBG_ERRORS, "NVRM: rm_init_rm() failed!\n");
        goto lock_exit;
    }

    /* nv_module_state_init: the control device's state and locks */
    if (nvxnu_gpu_init(ctl, NULL, NVXNU_MINOR_CONTROL) != NV_OK)
        goto rm_exit;
    ctl->nv.os_state = ctl;
    if (!lock_init_locks(ctl))
        goto ctl_exit;
    /* nvidia_init_module: nv_uvm_init after the module state, before the PCI driver (here: before any probe) */
    if (nvxnu_uvm_layer_init() != 0) {
        nv_printf(NV_DBG_ERRORS, "NVRM: nv_uvm_init() failed!\n");
        goto ctl_exit;
    }
    os_mem_set(minor_used, 0, sizeof(minor_used));
    num_probed_nv_devices = 0;
    num_nv_devices = 0;
    module_ready = NV_TRUE;
    nv_printf(NV_DBG_ERRORS, "NVRM: loading %s\n", "NVIDIA open RM, XNU layer");
    return 0;

ctl_exit:
    lock_destroy_locks(ctl);
    nvxnu_gpu_fini(ctl);
rm_exit:
    rm_shutdown_rm(NULL);
lock_exit:
    os_free_semaphore(devices_lock);
    devices_lock = NULL;
layer_exit:
    nvxnu_layer_fini();
    return -1;
}

void nvxnu_module_stop(void)
{
    nvxnu_gpu_t *ctl = nvxnu_ctl_gpu();

    if (!module_ready)
        return;
    if (num_probed_nv_devices != 0)
        nv_printf(NV_DBG_ERRORS, "NVRM: unloading with %d device(s) still probed\n", num_probed_nv_devices);
    module_ready = NV_FALSE;
    nvxnu_uvm_layer_exit();   /* nvidia_exit_module: nv_uvm_exit before nv_module_exit */
    lock_destroy_locks(ctl);  /* nv_module_state_exit */
    nvxnu_gpu_fini(ctl);
    rm_shutdown_rm(NULL);
    os_free_semaphore(devices_lock);
    devices_lock = NULL;
    nvxnu_layer_fini();
}

/* --- interrupts ----------------------------------------------------------------------------------------------- */

/* nvidia_isr_bh_unlocked, on the GPU's bottom-half queue. The queue has one thread, so its runs never overlap. */
static void isr_bh_unlocked(void *data)
{
    nv_state_t *nv = data;

    if (NV_IS_DEVICE_INACCESSIBLE(nv)) {
        nv_printf(NV_DBG_INFO, "NVRM: GPU is lost, skipping unlocked ISR bottom half\n");
        return;
    }
    rm_isr_bh_unlocked(NULL, nv);
}

/*
 * ISR fence (K1 15-dic panic, NVGRM 72E9FCBD): the RM services the display's low-latency interrupts without the GPUs
 * lock (unix_intr.c _osIsrIntrMask_GpusUnlocked), and an RG semaphore interrupt walks the server's share map
 * (kheadHandleRgSemIntr -> kdispNotifyEvent -> serverShareIterNext) while a process's teardown frees a share of it:
 * objDynamicCastById on freed memory, page fault in kernel_task. The map's own spinlock covers insert and remove,
 * never that walk. Here the handler runs on its IOWorkLoop (thread context), so an RM call that adds or removes
 * objects (alloc, free, a connection's cleanup) first waits out a running handler, and a handler that finds one in
 * progress sets the interrupt aside; the last call out runs it on the work loop (nvxnu_kpi_irq_kick). The GSP-RM's
 * calls wait by polling, not on this interrupt, so a call never waits for a set-aside handler.
 */
static NvS32 isr_fence_busy;      /* RM calls between enter and exit */
static NvS32 isr_running;         /* a handler is past its check */
static nvxnu_gpu_t *isr_deferred[NV_MAX_GPUS];
static NvU64 isr_fence_deferrals; /* for K1 */

void nvxnu_isr_fence_enter(void)
{
    NvU32 spins = 0;

    __atomic_add_fetch(&isr_fence_busy, 1, __ATOMIC_SEQ_CST);
    while (__atomic_load_n(&isr_running, __ATOMIC_SEQ_CST)) {   /* a handler that started before: let it end */
        if (++spins < 1000)
            (void)os_delay_us(10);
        else
            (void)os_delay(1);
    }
}

void nvxnu_isr_fence_exit(void)
{
    NvU32 i;

    if (__atomic_sub_fetch(&isr_fence_busy, 1, __ATOMIC_SEQ_CST) != 0)
        return;
    for (i = 0; i < NV_MAX_GPUS; i++) {
        nvxnu_gpu_t *g = __atomic_exchange_n(&isr_deferred[i], NULL, __ATOMIC_SEQ_CST);

        if (g != NULL && g->irq != NULL)
            nvxnu_kpi_irq_kick(g->irq);
    }
}

/* the handler's side: NV_TRUE when it may go on (isr_running set; isr_leave after) */
static NvBool isr_admit(nvxnu_gpu_t *g)
{
    __atomic_store_n(&isr_running, 1, __ATOMIC_SEQ_CST);
    if (__atomic_load_n(&isr_fence_busy, __ATOMIC_SEQ_CST) == 0)
        return NV_TRUE;
    __atomic_store_n(&isr_running, 0, __ATOMIC_SEQ_CST);
    if (g->minor < NV_MAX_GPUS)
        __atomic_store_n(&isr_deferred[g->minor], g, __ATOMIC_SEQ_CST);
    isr_fence_deferrals++;
    /* the fence may have closed between the check and the store above: then nobody is left to kick it */
    if (__atomic_load_n(&isr_fence_busy, __ATOMIC_SEQ_CST) == 0 && g->minor < NV_MAX_GPUS &&
        __atomic_exchange_n(&isr_deferred[g->minor], NULL, __ATOMIC_SEQ_CST) == g) {
        __atomic_store_n(&isr_running, 1, __ATOMIC_SEQ_CST);
        if (__atomic_load_n(&isr_fence_busy, __ATOMIC_SEQ_CST) == 0)
            return NV_TRUE;
        __atomic_store_n(&isr_running, 0, __ATOMIC_SEQ_CST);
        __atomic_store_n(&isr_deferred[g->minor], g, __ATOMIC_SEQ_CST);
    }
    return NV_FALSE;
}

static void isr_leave(void) { __atomic_store_n(&isr_running, 0, __ATOMIC_SEQ_CST); }

/* nvidia_isr then, when the RM asks, nvidia_isr_kthread_bh. D-K13: called on the GPU's work loop with the source
 * masked; the top half is marked as interrupt context for the RM, the bottom half runs as Linux's threaded handler,
 * which may sleep. */
static void gpu_interrupt(void *arg)
{
    nvxnu_gpu_t *g = arg;
    nv_state_t *nv = &g->nv;
    NvU32 need_bh = 0, faults = 0;
    NvBool handled, uvm_handled = NV_FALSE;
    const NvU8 *uuid;

    if (!isr_admit(g))
        return;  /* set aside: run when the RM call in progress ends */
    nvxnu_kpi_isr_enter();
    (void)rm_gpu_handle_mmu_faults(NULL, nv, &faults);
    /* nvidia_isr: UVM's top half first (NV_OK: the interrupt was UVM's; NV_ERR_NO_INTR_PENDING or
     * NV_WARN_MORE_PROCESSING_REQUIRED: not, or not now), then the RM's. A GPU without a cached UUID cannot be one UVM
     * registered (registration goes by UUID), so it is not asked; Linux would hand nv_uvm_event_interrupt NULL. */
    uuid = nv_get_cached_uuid(nv);
    if (uuid != NULL && nv_uvm_event_interrupt(uuid) == NV_OK)
        uvm_handled = NV_TRUE;
    handled = rm_isr(NULL, nv, &need_bh);
    nvxnu_kpi_isr_exit();
    isr_leave();

    g->irq_total++;
    if (!handled && !uvm_handled && faults == 0)
        g->irq_unhandled++;

    if (need_bh) {
        if (NV_IS_DEVICE_INACCESSIBLE(nv))
            nv_printf(NV_DBG_INFO, "NVRM: GPU is lost, skipping ISR bottom half\n");
        else
            rm_isr_bh(NULL, nv);
    } else if (faults != 0) {
        (void)nvxnu_workq_schedule(g->bh_q, &g->bh_item);  /* takes the GPU lock: not on the work loop */
    }
}

static void release_irq(nvxnu_gpu_t *g)
{
    if (g->irq != NULL)
        nvxnu_kpi_irq_disable(g->irq);  /* waits for a running handler */
    if (g->bh_q != NULL) {
        nvxnu_workq_destroy(g->bh_q);  /* runs what is queued, then stops */
        g->bh_q = NULL;
    }
    if (g->irq != NULL) {
        if (g->minor < NV_MAX_GPUS)
            (void)__atomic_exchange_n(&isr_deferred[g->minor], NULL, __ATOMIC_SEQ_CST);  /* no kick after this */
        nvxnu_kpi_irq_detach(g->irq);
        g->irq = NULL;
    }
    g->nv.flags &= ~NV_FLAG_USES_MSI;
}

/* nv.c: the RM asks for an FLR (NV_FLAG_TRIGGER_FLR, GB10B and GB10C only in 620.70.06) after a failed start or a
 * shutdown, and the OS layer resets the function. */
static void trigger_flr_if_requested(nvxnu_gpu_t *g)
{
    nv_state_t *nv = &g->nv;

    if (nv->flags & NV_FLAG_TRIGGER_FLR) {
        if (g->os_device != NULL) {
            nv_printf(NV_DBG_INFO, "NVRM: Trigger FLR!\n");
            os_pci_trigger_flr(g->os_device);
        } else {
            nv_printf(NV_DBG_ERRORS, "NVRM: FLR not supported by the device!\n");
        }
        nv->flags &= ~NV_FLAG_TRIGGER_FLR;
    }
}

/* K1 (D-K25): on the first K1 boot a start failed after the GSP-RM had booted, and RmShutdownAdapter, which unloads
 * the GSP only after GPU state init (gpuStateDestroy), left WPR2 up: every later open in that boot failed with
 * "unexpected WPR2 already up" until a reboot. Linux behaves the same, and only resets the function when the RM asks.
 * xnvgflr=1 (K1 boots only) asks for it after every failed rm_init_adapter, so the next open finds the GPU reset:
 * nvxnu_kpi_k1_flr_on_failure, read in start_device below. */

/* K1 (D-K27): on the second K1 boot NVGDisplay's console thread opened the GPU 3 s into the boot, before the root and
 * Data volumes were mounted ("rootvnode is not set"); the GSP firmware could not be read and the start failed. Linux
 * has the same window (request_firmware before the root file system) and loads such modules from the initramfs. Here,
 * during the first minutes of the boot only, an open waits until the firmware file can be found, outside every RM
 * lock, then starts the adapter as usual. After that window, or once the file is there, nothing waits. */
/* K1 (D-K32): BAR1 is resized and placed before anything maps it (nvxnu_pci_place_bar1), at xnvgbar1=<base>, or,
 * with no xnvgbar1, at the slot the host bridge's _CRS offers (nvxnu_bar1_auto.h); xnvgbar1=0 leaves it alone. */
static void place_bar1(void *os_device, struct nvxnu_pci_info *pi)
{
    unsigned long long base = nvxnu_kpi_k1_bar1_base();
    uint64_t con, con_len;
    int rc, quiet;

    if (base == 0 && nvxnu_kpi_k1_bar1_auto()) {
        static unsigned char crs[4096];
        int len = nvxnu_kpi_host_crs(os_device, crs, sizeof crs);

        if (len > 0)
            base = nvxnu_pci_bar1_auto_base(os_device, pi, crs, (unsigned int)len, nvxnu_kpi_cpu_phys_bits());
        else
            nv_printf(NV_DBG_ERRORS, "NVRM: BAR1 placement: the host bridge's _CRS could not be read; BAR1 left alone\n");
        nvxnu_kpi_crumb("bar1-auto", (long long)base);
    }
    if (base == 0)
        return;
    /* D-K41: no console access through BAR1 while it moves; given back when nothing moved */
    nvxnu_bar1_console_range(pi->bar[1].phys, pi->bar[1].size, base, &con, &con_len);
    quiet = nvxnu_kpi_console_quiet(con, con_len, 1);
    if (quiet == 2 && pi->bar[1].size == 0)
        nv_printf(NV_DBG_ERRORS, "NVRM: BAR1 had no address from macOS; boot console silenced before placing it\n");
    rc = nvxnu_pci_place_bar1(os_device, nvxnu_kpi_pci_upstream_bridge(os_device), pi, base, nvxnu_kpi_cpu_phys_bits());
    nvxnu_kpi_crumb(rc == 1 ? "bar1-placed" : "bar1-left", rc);
    if (rc != 1) {
        if (quiet == 2)
            (void)nvxnu_kpi_console_quiet(con, con_len, 0);
        return;
    }
    /* D-K41, as the reference driver's NVRM (nvrmAutoGoSettleMs: 500 ms with BAR1 placed, 10 s on Turing): the card settles after
     * the move before anything touches it; xnvgsettle=<ms> overrides (0: none) */
    {
        int ms = nvxnu_kpi_boot_int("xnvgsettle", nvxnu_bar1_settle_ms(pi->device));
        if (ms > 0)
            nvxnu_kpi_sleep_ms((unsigned int)(ms > 120000 ? 120000 : ms));
        nvxnu_kpi_crumb("bar1-settled", ms);
    }
    rc = nvxnu_pci_bar1_console_follow(os_device);  /* D-K34/D-K36 */
    nv_printf(NV_DBG_ERRORS, "NVRM: boot console %s\n",
              rc == 2 ? "silenced until a framebuffer takes over (it sat in the old BAR1)" :
              rc == 1 ? "moved with BAR1 (xnvgcons=2)" :
              rc == 0 ? "not in the old BAR1 (or xnvgcons=0): left where it was" : "change refused by the platform");
    nvxnu_kpi_crumb("console-follow", rc);
}

/* K1 (D-K31): BAR1's size and what Resizable BAR offers, once per probe, read only (see nvxnu_pci_rebar). */
static void report_bar1(nv_state_t *nv, void *os_device)
{
    NvU32 sizes = 0, cur = 0, bar = (nv->fb->offset - NVRM_PCICFG_BAR_OFFSET(0)) / 4;
    NvU32 k, lo = 0, hi = 0;

    if (nv->fb->size == 0)
        return;
    if (!nvxnu_pci_rebar(os_device, bar, &sizes, &cur)) {
        nv_printf(NV_DBG_ERRORS, "NVRM: BAR1 (BAR%u) 0x%llx, %llu MiB; no Resizable BAR control for it\n", bar,
                  nv->fb->cpu_address, nv->fb->size >> 20);
        nvxnu_kpi_crumb("bar1-mb", (long long)(nv->fb->size >> 20));
        return;
    }
    for (k = 28; k-- > 0;)
        if (sizes & (1u << k)) {
            lo = k;
            if (hi == 0)
                hi = k;
        }
    nv_printf(NV_DBG_ERRORS, "NVRM: BAR1 (BAR%u) 0x%llx, %llu MiB; Resizable BAR set to %llu MiB, offers %llu MiB to "
              "%llu MiB (mask 0x%x)\n", bar, nv->fb->cpu_address, nv->fb->size >> 20, 1ull << cur, 1ull << lo,
              1ull << hi, sizes);
    nvxnu_kpi_crumb("bar1-mb", (long long)(nv->fb->size >> 20));
}

static void wait_for_firmware_volume(void)
{
    static const char probe[] = NVXNU_FW_DIR "gsp_ga10x.bin";  /* any shipped file: the directory is what matters */
    unsigned long long t0;

    if (!nvxnu_kpi_booting() || nvxnu_kpi_file_stat(probe, NULL) == 0)
        return;
    t0 = nvxnu_kpi_uptime_ns();
    nv_printf(NV_DBG_ERRORS, "NVRM: GPU start waits for the firmware volume (%s not readable yet)\n", NVXNU_FW_DIR);
    nvxnu_kpi_crumb("fw-wait", 0);
    while (nvxnu_kpi_booting() && nvxnu_kpi_file_stat(probe, NULL) != 0)
        nvxnu_kpi_sleep_ms(500);
    nv_printf(NV_DBG_ERRORS, "NVRM: firmware volume wait ended after %llu ms\n",
              (nvxnu_kpi_uptime_ns() - t0) / 1000000ull);
    nvxnu_kpi_crumb("fw-wait-done", (long long)((nvxnu_kpi_uptime_ns() - t0) / 1000000ull));
}

/* --- start and stop: rm_init_adapter and its interrupt ------------------------------------------------------- */

static int start_device(nvxnu_gpu_t *g)
{
    nv_state_t *nv = &g->nv;
    NvBool persistent = (nv->flags & NV_FLAG_PERSISTENT_SW_STATE) ? NV_TRUE : NV_FALSE;
    NvU32 msi_config = 0;
    int is_msi = 0;
    int rc;

    if (nv->pci_info.device_id == 0) {
        nv_printf(NV_DBG_ERRORS, "NVRM: open of non-existent GPU with minor number %u\n", g->minor);
        return -NVXNU_ENXIO;
    }
    wait_for_firmware_volume();
    if (rm_ref_dynamic_power(NULL, nv, persistent ? NV_DYNAMIC_PM_FINE : NV_DYNAMIC_PM_COARSE) != NV_OK)
        return -NVXNU_EINVAL;

    if (!persistent) {
        (void)rm_read_registry_dword(NULL, nv, NV_REG_ENABLE_MSI, &msi_config);
        g->bh_item.fn = isr_bh_unlocked;
        g->bh_item.data = nv;
        g->bh_item.pending = 0;
        g->bh_q = nvxnu_workq_create();
        if (g->bh_q == NULL) {
            rc = -NVXNU_EIO;
            goto failed;
        }
        g->irq = nvxnu_kpi_irq_attach(g->os_device, msi_config == 1, gpu_interrupt, g, &is_msi);
        if (g->irq == NULL) {
            NV_DEV_PRINTF(NV_DBG_ERRORS, nv, "No interrupts of any type are available. Cannot use this GPU.\n");
            rc = -NVXNU_EIO;
            goto failed;
        }
        if (is_msi)
            nv->flags |= NV_FLAG_USES_MSI;
        nvxnu_kpi_irq_enable(g->irq);
    }

    nvxnu_kpi_crumb("gpu-init", (long long)nv->pci_info.device_id);  /* K1: before the GSP is booted */
    g->gsp_fw_given = NV_FALSE;
    if (!rm_init_adapter(NULL, nv)) {
        NV_DEV_PRINTF(NV_DBG_ERRORS, nv, "rm_init_adapter failed, device minor number %u\n", g->minor);
        nvxnu_kpi_crumb("gpu-init-failed", g->minor);
        /* D-K27: only a start that got the GSP firmware can have booted the GSP-RM and left WPR2 up. An FLR after an
         * earlier failure resets a GPU that needs nothing, and turns off the firmware console it was scanning out
         * (second K1 boot: no signal). */
        if (nvxnu_kpi_k1_flr_on_failure() && g->gsp_fw_given)
            nv->flags |= NV_FLAG_TRIGGER_FLR;
        rc = -NVXNU_EIO;
        goto failed;
    }
    nvxnu_kpi_crumb("gpu-init-ok", g->minor);
    (void)rm_get_gpu_uuid_raw(NULL, nv);  /* cache the UUID for later callers */
    nv->flags |= NV_FLAG_INITIALIZED;
    rm_request_dnotifier_state(NULL, nv);
    rm_unref_dynamic_power(NULL, nv, NV_DYNAMIC_PM_FINE);  /* balanced at the start of stop_device */
    return 0;

failed:
    if (!persistent)
        release_irq(g);
    trigger_flr_if_requested(g);
    rm_unref_dynamic_power(NULL, nv, persistent ? NV_DYNAMIC_PM_FINE : NV_DYNAMIC_PM_COARSE);
    return rc;
}

/* nv_shutdown_adapter */
static void shutdown_adapter(nvxnu_gpu_t *g)
{
    rm_disable_adapter(NULL, &g->nv);
    release_irq(g);
    rm_shutdown_adapter(NULL, &g->nv);
    trigger_flr_if_requested(g);
}

static void stop_device(nvxnu_gpu_t *g)
{
    nv_state_t *nv = &g->nv;

    if (!(nv->flags & NV_FLAG_INITIALIZED))
        return;  /* start failed, the GPU was excluded, or it was never opened */
    nvxnu_kpi_crumb("gpu-stop", g->minor);
    rm_ref_dynamic_power(NULL, nv, NV_DYNAMIC_PM_FINE);
    if (!nv->removed) {
        if (nv->flags & NV_FLAG_PERSISTENT_SW_STATE)
            rm_disable_adapter(NULL, nv);
        else
            shutdown_adapter(g);
    }
    nv->flags &= ~NV_FLAG_INITIALIZED;
    rm_unref_dynamic_power(NULL, nv,
                           (nv->flags & NV_FLAG_PERSISTENT_SW_STATE) ? NV_DYNAMIC_PM_FINE : NV_DYNAMIC_PM_COARSE);
}

/* --- probe and remove ------------------------------------------------------------------------------------------- */

static NvBool bar_valid(const struct nvxnu_pci_bar *b)
{
    return (b->phys != 0 && b->size != 0) ? NV_TRUE : NV_FALSE;
}

static NvBool bar_is_memory(const struct nvxnu_pci_bar *b)
{
    return (bar_valid(b) && !(b->flags & NVXNU_BAR_IO)) ? NV_TRUE : NV_FALSE;
}

/* nv_pci_validate_bars: the upper half of a 64-bit prefetchable BAR looks empty, and that is fine. */
static NvBool validate_bars(const struct nvxnu_pci_info *pi, NvBool only_bar0)
{
    unsigned int i, j;
    NvBool last_bar_64bit = NV_FALSE;

    for (i = 0, j = 0; i < NVRM_PCICFG_NUM_BARS && j < NV_GPU_NUM_BARS; i++) {
        const struct nvxnu_pci_bar *b = &pi->bar[i];

        if (bar_valid(b)) {
            if ((b->flags & NVXNU_BAR_64) && (b->flags & NVXNU_BAR_PREFETCH))
                last_bar_64bit = NV_TRUE;
            j++;
            if (only_bar0)
                return NV_TRUE;
            continue;
        }
        if (last_bar_64bit) {
            last_bar_64bit = NV_FALSE;
            continue;
        }
        nv_printf(NV_DBG_ERRORS,
                  "NVRM: This PCI I/O region assigned to your NVIDIA device is invalid:\n"
                  "NVRM: BAR%u is %lluM @ 0x%llx (PCI:%04x:%02x:%02x.%x)\n", i, b->size >> 20, b->phys,
                  pi->domain, pi->bus, pi->slot, pi->function);
        return NV_FALSE;
    }
    return NV_TRUE;
}

static int minor_assign(nvxnu_gpu_t *g)
{
    NvU32 m;

    for (m = 0; m < NVXNU_MINOR_CONTROL; m++) {
        if (!minor_used[m]) {
            minor_used[m] = 1;
            g->minor = m;
            return 0;
        }
    }
    return -1;
}

static void minor_release(nvxnu_gpu_t *g)
{
    if (g->minor < NVXNU_MINOR_CONTROL)
        minor_used[g->minor] = 0;
}

/* nv_set_init_on_probe */
static NvBool init_on_probe_policy(nv_state_t *nv)
{
    const char *reason = NULL;

    switch (NVreg_GpuInitOnProbe) {
    case NV_GPU_INIT_ON_PROBE_FORCE_OFF:
        return NV_FALSE;
    case NV_GPU_INIT_ON_PROBE_FORCE_ON:
        return NV_TRUE;
    case NV_GPU_INIT_ON_PROBE_AUTO:
        if (nv->is_tegra_pci_igpu)
            reason = "Tegra PCI iGPU";
        else if (NVreg_EnableNUMA)
            reason = "NUMA platform";
        else if (os_cc_enabled)
            reason = "confidential computing enabled";
        if (reason != NULL) {
            NV_DEV_PRINTF(NV_DBG_INFO, nv, "Init-on-probe: disabled (AUTO: %s)\n", reason);
            return NV_FALSE;
        }
        return NV_TRUE;
    default:
        NV_DEV_PRINTF(NV_DBG_ERRORS, nv, "Init-on-probe: invalid NVreg_GpuInitOnProbe=%u; falling back to disabled\n",
                      NVreg_GpuInitOnProbe);
        return NV_FALSE;
    }
}

/* nv_is_uuid_in_gpu_exclusion_list: a comma-separated list of exact "GPU-..." UUIDs; ExcludedGpus wins over the
 * older GpuBlacklist. */
static NvBool uuid_in_exclusion_list(const char *uuid)
{
    const char *input = NVreg_ExcludedGpus != NULL ? NVreg_ExcludedGpus : NVreg_GpuBlacklist;
    char *list, *tok, *p;
    NvBool found = NV_FALSE;

    if (input == NULL || (list = rm_remove_spaces(input)) == NULL)
        return NV_FALSE;
    for (tok = p = list; !found; p++) {
        if (*p == ',' || *p == '\0') {
            NvBool last = (*p == '\0') ? NV_TRUE : NV_FALSE;

            *p = '\0';
            found = (os_string_compare(tok, uuid) == 0) ? NV_TRUE : NV_FALSE;
            if (last)
                break;
            tok = p + 1;
        }
    }
    os_free_mem(list);
    return found;
}

/* nv_check_and_exclude_gpu */
static void check_and_exclude_gpu(nv_state_t *nv)
{
    char *uuid;

    if (NVreg_ExcludeAllGpus) {
        NV_DEV_PRINTF(NV_DBG_INFO, nv, "Excluding all GPUs as requested\n");
        nv->flags |= NV_FLAG_EXCLUDE;
        return;
    }
    uuid = rm_get_gpu_uuid(NULL, nv);
    if (uuid == NULL) {
        NV_DEV_PRINTF(NV_DBG_INFO, nv, "Unable to read UUID");
        return;
    }
    if (uuid_in_exclusion_list(uuid)) {
        NV_STATUS st = rm_exclude_adapter(NULL, nv);

        if (st != NV_OK) {
            NV_DEV_PRINTF_STATUS(NV_DBG_ERRORS, nv, st, "Failed to exclude GPU %s", uuid);
        } else {
            nv->flags |= NV_FLAG_EXCLUDE;
            NV_DEV_PRINTF(NV_DBG_INFO, nv, "Excluded GPU %s successfully\n", uuid);
        }
    }
    os_free_mem(uuid);
}

static NvBool console_in_bars(const struct nvxnu_pci_info *pi)
{
    unsigned long long phys;
    unsigned int w, h, d, p, i;

    if (!nvxnu_kpi_boot_console(&phys, &w, &h, &d, &p))
        return NV_FALSE;
    for (i = 0; i < NVRM_PCICFG_NUM_BARS; i++) {
        const struct nvxnu_pci_bar *b = &pi->bar[i];

        if (bar_is_memory(b) && phys >= b->phys && phys - b->phys < b->size)
            return NV_TRUE;
    }
    return NV_FALSE;
}

void *nvxnu_device_probe(void *os_device)
{
    struct nvxnu_pci_info pi;
    nvxnu_gpu_t *g = NULL;
    nv_state_t *nv;
    unsigned int i, j;
    NvBool enabled = NV_FALSE, minor_taken = NV_FALSE, gpu_ready = NV_FALSE;

    if (!module_ready || !nvxnu_may_sleep() || nvxnu_kpi_pci_info(os_device, &pi) != 0)
        return NULL;
    nv_printf(NV_DBG_SETUP, "NVRM: probing 0x%x 0x%x, class 0x%x\n", pi.vendor, pi.device, pi.class_code);

    if (!rm_wait_for_bar_firewall(NULL, pi.domain, (NvU8)pi.bus, (NvU8)pi.slot, (NvU8)pi.function, pi.device,
                                  pi.subsystem_device)) {
        nv_printf(NV_DBG_ERRORS, "NVRM: failed to wait for bar firewall to lower\n");
        return NULL;
    }
    if (!rm_is_supported_pci_device((pi.class_code >> 16) & 0xff, (pi.class_code >> 8) & 0xff, pi.vendor, pi.device,
                                    pi.subsystem_vendor, pi.subsystem_device, NV_FALSE)) {
        nv_printf(NV_DBG_ERRORS, "NVRM: ignoring the legacy GPU %04x:%02x:%02x.%x\n", pi.domain, pi.bus, pi.slot,
                  pi.function);
        return NULL;
    }
    num_probed_nv_devices++;

    if (nvxnu_kpi_pci_enable(os_device) != 0) {
        nv_printf(NV_DBG_ERRORS, "NVRM: pci_enable_device failed, aborting\n");
        goto failed;
    }
    enabled = NV_TRUE;
    if (pi.irq_line == 0 && !pi.has_msix && !pi.has_msi) {
        nv_printf(NV_DBG_ERRORS, "NVRM: Can't find an IRQ for your NVIDIA card!\n");
        goto failed;
    }
    if (!validate_bars(&pi, NV_TRUE))
        goto failed;
    place_bar1(os_device, &pi);

    if (os_alloc_mem((void **)&g, sizeof(*g)) != NV_OK) {
        nv_printf(NV_DBG_ERRORS, "NVRM: failed to allocate memory\n");
        g = NULL;
        goto failed;
    }
    os_mem_set(g, 0, sizeof(*g));
    nv = &g->nv;
    os_mem_copy(nv->cached_gpu_info.vbios_version, "??.??.??.??.??", 15);

    for (i = 0; i < NVRM_PCICFG_NUM_BARS; i++) {
        if (bar_is_memory(&pi.bar[i])) {
            nv->bars[NV_GPU_BAR_INDEX_REGS].offset = NVRM_PCICFG_BAR_OFFSET(i);
            nv->bars[NV_GPU_BAR_INDEX_REGS].cpu_address = pi.bar[i].phys;
            nv->bars[NV_GPU_BAR_INDEX_REGS].size = pi.bar[i].size;
            break;
        }
    }
    nv->regs = &nv->bars[NV_GPU_BAR_INDEX_REGS];

    devices_take();
    if (minor_assign(g) != 0) {
        devices_drop();
        goto failed;
    }
    devices_drop();
    minor_taken = NV_TRUE;
    if (nvxnu_gpu_init(g, os_device, g->minor) != NV_OK)  /* 32-bit DMA until the RM sets its width */
        goto failed;
    gpu_ready = NV_TRUE;

    nv->pci_info.vendor_id = pi.vendor;
    nv->pci_info.device_id = pi.device;
    nv->subsystem_id = pi.subsystem_device;
    nv->subsystem_vendor = pi.subsystem_vendor;
    nv->os_state = g;
    nv->pci_info.domain = pi.domain;
    nv->pci_info.bus = (NvU8)pi.bus;
    nv->pci_info.slot = (NvU8)pi.slot;
    nv->pci_info.function = (NvU8)pi.function;
    nv->handle = os_device;

    if (!lock_init_locks(g))
        goto err_not_supported;
    if (rm_is_supported_device(NULL, nv) != NV_OK)
        goto err_not_supported;
    if (!rm_init_private_state(NULL, nv)) {
        NV_DEV_PRINTF(NV_DBG_ERRORS, nv, "rm_init_private_state() failed!\n");
        goto err_not_supported;
    }
    /* RM's name for the card ("NVIDIA GeForce RTX 5050"), as the driver of reference publishes it */
    nvxnu_kpi_pci_set_model(os_device, rm_get_device_name(pi.device, pi.subsystem_vendor, pi.subsystem_device));
    if (!nv->is_tegra_pci_igpu && !validate_bars(&pi, NV_FALSE))
        goto err_zero_dev;

    if (!nv->is_tegra_pci_igpu) {
        for (i = 0, j = 0; i < NVRM_PCICFG_NUM_BARS && j < NV_GPU_NUM_BARS; i++) {
            if (j == NV_GPU_BAR_INDEX_REGS) {
                j++;
                continue;
            }
            if (bar_is_memory(&pi.bar[i])) {
                nv->bars[j].offset = NVRM_PCICFG_BAR_OFFSET(i);
                nv->bars[j].cpu_address = pi.bar[i].phys;
                nv->bars[j].size = pi.bar[i].size;
                j++;
            }
        }
    }
    nv->fb = &nv->bars[NV_GPU_BAR_INDEX_FB];
    report_bar1(nv, os_device);
    nv->interrupt_line = pi.irq_line;
    nv->ats_support = NV_FALSE;

    nvxnu_kpi_pci_set_master(os_device, 1);
    nv->primary_vga = console_in_bars(&pi);

    if (NV_IS_DEVICE_INACCESSIBLE(nv)) {
        NV_DEV_PRINTF(NV_DBG_INFO, nv, "GPU is lost, skipping nv_pci_probe\n");
        goto err_zero_dev;
    }
    nv->cpu_numa_node_id = -1;  /* NUMA_NO_NODE */
    g->init_on_probe = init_on_probe_policy(nv);

    nv_printf(NV_DBG_INFO, "NVRM: PCI:%04x:%02x:%02x.%x (%04x:%04x): BAR0 @ 0x%llx (%lluMB)\n", pi.domain, pi.bus,
              pi.slot, pi.function, pi.vendor, pi.device, nv->regs->cpu_address, nv->regs->size >> 20);
    nv_printf(NV_DBG_INFO, "NVRM: PCI:%04x:%02x:%02x.%x (%04x:%04x): BAR1 @ 0x%llx (%lluMB)\n", pi.domain, pi.bus,
              pi.slot, pi.function, pi.vendor, pi.device, nv->fb->cpu_address, nv->fb->size >> 20);
    num_nv_devices++;

    rm_init_dynamic_power_management(NULL, nv, NV_FALSE);  /* no ACPI power resources (_PR3) without ACPI */
    (void)rm_get_gpu_uuid_raw(NULL, nv);
    rm_set_rm_firmware_requested(NULL, nv);
    check_and_exclude_gpu(nv);

    if (g->init_on_probe && !(nv->flags & NV_FLAG_EXCLUDE)) {
        int rc = start_device(g);

        if (rc != 0)  /* the device stays registered, as on Linux, and opens report the failure */
            nv_printf(NV_DBG_ERRORS, "NVRM: GPU %04x:%02x:%02x.%x init failed during probe (ret=%d).\n", pi.domain,
                      pi.bus, pi.slot, pi.function, rc);
    }

    /* Listed only once complete; nothing after the notification may fail. */
    nvxnu_gpu_publish(g);
    rm_notify_gpu_addition(NULL, nv);
    nvxnu_modeset_probe(g);  /* NVGDisplay, when it has registered (nv-pci.c: nvidia_modeset_probe) */
    rm_enable_dynamic_power_management(NULL, nv);  /* last: from here the GPU may be powered down */
    if (nv->ats_support)  /* nv-pci.c, after the last step of probe */
        nv_ats_supported = NV_TRUE;
    else
        nv_non_ats_device_present = NV_TRUE;
    return g;

err_zero_dev:
    rm_free_private_state(NULL, nv);
err_not_supported:
    lock_destroy_locks(g);
failed:
    if (gpu_ready)
        nvxnu_gpu_fini(g);
    if (minor_taken) {
        devices_take();
        minor_release(g);
        devices_drop();
    }
    if (enabled)
        nvxnu_kpi_pci_set_master(os_device, 0);  /* NV_PCI_DISABLE_DEVICE keeps memory decoding on */
    if (g != NULL)
        os_free_mem(g);
    num_probed_nv_devices--;
    return NULL;
}

void nvxnu_device_shutdown(void *os_device, void *device)
{
    nvxnu_gpu_t *g = device;
    int rc;

    if (g != NULL) {
        g->nv.is_shutdown = NV_TRUE;
        if (g->irq != NULL)
            nvxnu_kpi_irq_disable(g->irq);
        if (os_device == NULL)
            os_device = g->os_device;
    }
    if (os_device == NULL)
        return;
    rc = nvxnu_pci_bar1_undo(os_device);
    nvxnu_kpi_spin_delay_us(1);  /* nv_pci_shutdown: 1 us for the bus-master disable to take effect */
    nv_printf(NV_DBG_ERRORS, "NVRM: shutdown: %s\n", rc == 1 ? "BAR1, the other moved BARs and the bridge window put back as "
              "the firmware left them; bus mastering off" : "bus mastering off (the BAR layout was not changed)");
    nvxnu_kpi_crumb("shutdown", rc);
}

/* --- system sleep (XnuNvgRM::setPowerState) ----------------------------------------------------------------------
 * As Linux's nvidia_suspend/nvidia_resume and nv_power_management, with the procfs path's channel preemption
 * (nv_preempt_user_channels / nv_restore_user_channels), because every VRAM allocation is preserved
 * (NVreg_PreserveVideoMemoryAllocations, nvxnu_registry.c): NVKMS first, user channels stopped, RM STANDBY (it copies
 * VRAM into its temporary file and unloads the GSP-RM); on wake the BAR layout this layer made goes back (IOPCIFamily
 * restores the config space it shadowed, not the Resizable BAR size nor the bridge window), the GPU must answer, RM
 * RESUME, user channels restarted, NVKMS resumed. macOS does not freeze processes for sleep as Linux does, so RMT
 * escapes are held at a gate from just before the suspend until the resume (nvxnu_pm_enter/leave around each one). */
static volatile NvU32 pm_closed, pm_inflight, pm_epochs;

unsigned int nvxnu_pm_epoch(void)
{
    return __atomic_load_n(&pm_epochs, __ATOMIC_SEQ_CST);
}

/* As nvxnu_pm_enter, giving up after ms: NVGAccelerator calls with the family's lock held, and macOS's own sleep
 * work may need that lock, so it must never wait for ever. */
int nvxnu_pm_enter_for(unsigned int ms)
{
    for (;;) {
        __atomic_add_fetch(&pm_inflight, 1, __ATOMIC_SEQ_CST);
        if (!__atomic_load_n(&pm_closed, __ATOMIC_SEQ_CST))
            return 1;
        __atomic_sub_fetch(&pm_inflight, 1, __ATOMIC_SEQ_CST);
        if (ms < 10)
            return 0;
        nvxnu_kpi_sleep_ms(10);
        ms -= 10;
    }
}

void nvxnu_pm_enter(void)
{
    for (;;) {
        __atomic_add_fetch(&pm_inflight, 1, __ATOMIC_SEQ_CST);
        if (!__atomic_load_n(&pm_closed, __ATOMIC_SEQ_CST))
            return;
        __atomic_sub_fetch(&pm_inflight, 1, __ATOMIC_SEQ_CST);
        while (__atomic_load_n(&pm_closed, __ATOMIC_SEQ_CST))
            nvxnu_kpi_sleep_ms(10);
    }
}

void nvxnu_pm_leave(void)
{
    __atomic_sub_fetch(&pm_inflight, 1, __ATOMIC_SEQ_CST);
}

/* Close the gate and wait at most ms for the escapes inside to leave; how many are still inside. */
static NvU32 pm_close(unsigned int ms)
{
    NvU32 n;

    __atomic_add_fetch(&pm_epochs, 1, __ATOMIC_SEQ_CST);
    __atomic_store_n(&pm_closed, 1, __ATOMIC_SEQ_CST);
    while ((n = __atomic_load_n(&pm_inflight, __ATOMIC_SEQ_CST)) != 0 && ms >= 10) {
        nvxnu_kpi_sleep_ms(10);
        ms -= 10;
    }
    return n;
}

static void pm_open(void)
{
    __atomic_store_n(&pm_closed, 0, __ATOMIC_SEQ_CST);
}

int nvxnu_device_suspend(void *device)
{
    nvxnu_gpu_t *g = device;
    nv_state_t *nv;
    NV_STATUS st, cst = NV_OK;
    NvU64 saved0;
    NvU32 busy;

    if (g == NULL)
        return -NVXNU_EINVAL;
    nv = &g->nv;
    busy = pm_close(10000);
    if (busy != 0)
        nv_printf(NV_DBG_ERRORS, "NVRM: sleep: %u RMT escape(s) still running after 10 s; suspending anyway\n", busy);
    (void)os_acquire_semaphore(g->ldata_lock);
    if (!(nv->flags & (NV_FLAG_INITIALIZED | NV_FLAG_PERSISTENT_SW_STATE)) || (nv->flags & NV_FLAG_SUSPENDED)) {
        (void)os_release_semaphore(g->ldata_lock);
        nv_printf(NV_DBG_ERRORS, "NVRM: sleep: the GPU is not started; nothing to save\n");
        return 0;  /* the gate stays closed until the resume, as for a started GPU */
    }
    nvxnu_kpi_crumb("pm-suspend", g->minor);
    nvxnu_modeset_suspend(nv->gpu_id);
    if (nv->preserve_vidmem_allocations)
        cst = rm_stop_user_channels(NULL, nv);
    saved0 = nvxnu_tmpf_written();
    st = rm_power_management(NULL, nv, NV_PM_ACTION_STANDBY);
    if (g->irq != NULL)
        nvxnu_kpi_irq_disable(g->irq);
    nv->flags |= NV_FLAG_SUSPENDED;
    (void)os_release_semaphore(g->ldata_lock);
    nv_printf(NV_DBG_ERRORS, "NVRM: sleep: user channels stopped 0x%x, rm_power_management(STANDBY) 0x%x, %llu MiB of "
              "VRAM saved%s\n", cst, st, (nvxnu_tmpf_written() - saved0) >> 20,
              st == NV_OK ? "" : " (resume is still tried, as on Linux)");
    nvxnu_kpi_crumb("pm-suspended", (long long)st);
    return st == NV_OK ? 0 : -NVXNU_EIO;
}

int nvxnu_device_resume(void *device)
{
    nvxnu_gpu_t *g = device;
    nv_state_t *nv;
    NV_STATUS st = NV_ERR_GPU_IS_LOST, cst = NV_OK;
    NvU32 vendor = 0xffffffffu;

    if (g == NULL) {
        pm_open();
        return -NVXNU_EINVAL;
    }
    nv = &g->nv;
    (void)os_acquire_semaphore(g->ldata_lock);
    if (!(nv->flags & NV_FLAG_SUSPENDED)) {
        (void)os_release_semaphore(g->ldata_lock);
        pm_open();
        return 0;
    }
    nvxnu_kpi_crumb("pm-resume", g->minor);
    (void)nvxnu_pci_bar1_after_wake(g->os_device);
    (void)nvxnu_kpi_pci_cfg_read(g->os_device, 0, 4, &vendor);
    if ((vendor & 0xffffu) == 0x10de) {
        if (g->irq != NULL)
            nvxnu_kpi_irq_enable(g->irq);
        st = rm_power_management(NULL, nv, NV_PM_ACTION_RESUME);
    } else {
        nv_printf(NV_DBG_ERRORS, "NVRM: wake: the GPU does not answer (0x%x)\n", vendor);
    }
    if (st == NV_OK) {
        if (nv->preserve_vidmem_allocations)
            cst = rm_restart_user_channels(NULL, nv);
        nvxnu_modeset_resume(nv->gpu_id);
        nv->flags &= ~NV_FLAG_SUSPENDED;
    }
    (void)os_release_semaphore(g->ldata_lock);
    pm_open();  /* also when lost: the escapes then fail in the RM instead of waiting for ever */
    nv_printf(NV_DBG_ERRORS, "NVRM: wake: rm_power_management(RESUME) 0x%x, user channels restarted 0x%x%s\n", st, cst,
              st == NV_OK ? "" : " - GPU LOST until a restart");
    nvxnu_kpi_crumb("pm-resumed", (long long)st);
    return st == NV_OK ? 0 : -NVXNU_EIO;
}

void nvxnu_device_remove(void *device)
{
    nvxnu_gpu_t *g = device;
    nv_state_t *nv;

    if (g == NULL)
        return;
    nv = &g->nv;
    nv_printf(NV_DBG_SETUP, "NVRM: removing GPU %04x:%02x:%02x.%x\n", nv->pci_info.domain, nv->pci_info.bus,
              nv->pci_info.slot, nv->pci_info.function);

    nvxnu_modeset_remove(nv->gpu_id);  /* before the device lock, as nv-pci.c calls nvidia_modeset_remove */
    devices_take();
    (void)os_acquire_semaphore(g->ldata_lock);
    nvxnu_gpu_unpublish(g);
    rm_notify_gpu_removal(NULL, nv);

    if (g->usage_count != 0 && !nv->is_external_gpu) {
        nv_printf(NV_DBG_ERRORS, "NVRM: Attempting to remove device %04x:%02x:%02x.%x with non-zero usage count!\n",
                  nv->pci_info.domain, nv->pci_info.bus, nv->pci_info.slot, nv->pci_info.function);
        while (g->usage_count != 0) {  /* the user client closes its connections when its process goes */
            (void)os_release_semaphore(g->ldata_lock);
            devices_drop();
            (void)os_delay(500);
            devices_take();
            (void)os_acquire_semaphore(g->ldata_lock);
        }
        nv_printf(NV_DBG_ERRORS, "NVRM: Continuing with GPU removal for device %04x:%02x:%02x.%x\n",
                  nv->pci_info.domain, nv->pci_info.bus, nv->pci_info.slot, nv->pci_info.function);
    }

    rm_check_for_gpu_surprise_removal(NULL, nv);
    stop_device(g);
    rm_cleanup_dynamic_power_management(NULL, nv);
    minor_release(g);
    nv->removed = NV_TRUE;
    devices_drop();

    if ((nv->flags & NV_FLAG_PERSISTENT_SW_STATE) || (nv->flags & NV_FLAG_INITIALIZED)) {
        if (nv->flags & NV_FLAG_PERSISTENT_SW_STATE)
            rm_disable_gpu_state_persistence(NULL, nv);
        shutdown_adapter(g);
    }

    if (g->usage_count == 0 && g->locks_ready) {  /* nv_lock_destroy_locks: the RM's event locks */
        rm_destroy_event_locks(NULL, nv);
        g->locks_ready = NV_FALSE;
    }
    num_probed_nv_devices--;
    rm_i2c_remove_adapters(NULL, nv);
    rm_free_private_state(NULL, nv);
    num_nv_devices--;

    /* The wait above leaves no opens, except for an external GPU, which Linux also leaves to its last close. */
    if (g->usage_count == 0) {
        (void)os_release_semaphore(g->ldata_lock);
        lock_destroy_locks(g);  /* only the semaphore is left */
        nvxnu_kpi_pci_set_master(g->os_device, 0);
        nvxnu_gpu_fini(g);
        os_free_mem(g);
    } else {
        (void)os_release_semaphore(g->ldata_lock);
    }
}

/* --- open and close --------------------------------------------------------------------------------------------- */

/* nv_open_device, with ldata_lock held. */
static int open_locked(nvxnu_gpu_t *g)
{
    nv_state_t *nv = &g->nv;
    int rc = 0;

    if (nv->flags & NV_FLAG_EXCLUDE) {
        NV_DEV_PRINTF(NV_DBG_ERRORS, nv, "open() not permitted for excluded GPU\n");
        rc = -NVXNU_EPERM;
    } else if (NV_IS_DEVICE_INACCESSIBLE(nv) || nv->removed) {
        NV_DEV_PRINTF(NV_DBG_INFO, nv, "Device in removal process\n");
        rc = -NVXNU_ENODEV;
    } else if (!(nv->flags & NV_FLAG_INITIALIZED)) {
        if (g->init_on_probe) {
            NV_DEV_PRINTF(NV_DBG_ERRORS, nv, "GPU failed probe-time init, open returning -EIO\n");
            rc = -NVXNU_EIO;
        } else if (g->usage_count != 0) {
            NV_DEV_PRINTF(NV_DBG_ERRORS, nv, "Minor device %u is referenced without being open!\n", g->minor);
            rc = -NVXNU_EBUSY;
        } else {
            rc = start_device(g);
        }
    } else if (rm_is_device_sequestered(NULL, nv)) {
        NV_DEV_PRINTF(NV_DBG_ERRORS, nv, "Device is currently unavailable\n");
        rc = -NVXNU_EBUSY;
    }
    if (rc == 0)
        g->usage_count++;
    return rc;
}

/* nv_close_device, with ldata_lock held: the last close stops the device unless it was started at probe. */
static void close_locked(nvxnu_gpu_t *g)
{
    if (g->usage_count == 0) {
        nv_printf(NV_DBG_ERRORS, "NVRM: Attempting to close unopened minor device %u!\n", g->minor);
    } else if (--g->usage_count == 0 && !g->init_on_probe) {
        stop_device(g);
    }
}

int nvxnu_device_open(void *device)
{
    nvxnu_gpu_t *g = device;
    int rc;

    if (g == NULL)
        return 0;  /* the control device needs no start */
    (void)os_acquire_semaphore(g->ldata_lock);
    rc = open_locked(g);
    (void)os_release_semaphore(g->ldata_lock);
    return rc;
}

void nvxnu_device_close(void *device)
{
    nvxnu_gpu_t *g = device;

    if (g == NULL)
        return;
    (void)os_acquire_semaphore(g->ldata_lock);
    close_locked(g);
    (void)os_release_semaphore(g->ldata_lock);
}

/* --- K-UVM U2: what nv.c and nv-pci.c give nv_uvm_interface.c -------------------------------------------------- */

static void snapshot_one(nvxnu_gpu_t *g, void *ctx, NvU32 i)
{
    ((nvxnu_gpu_t **)ctx)[i] = g;
}

/*
 * find_uuid (candidate false) and find_uuid_candidate (true) of nv.c: a listed GPU with its ldata_lock held, or NULL.
 * The first pass looks for the UUID; with candidate, a second pass takes a GPU whose UUID is not cached yet (it may be
 * the one: rm_get_gpu_uuid_raw has not run on it). The device lock is held throughout, as LOCK_NV_LINUX_DEVICES:
 * removal takes it before it unlists a GPU, so the snapshot stays valid while the ldata locks are taken one by one.
 */
static nvxnu_gpu_t *find_uuid_locked(const NvU8 *uuid, NvBool candidate)
{
    nvxnu_gpu_t *list[NV_MAX_GPUS], *found = NULL;
    NvBool has_missing = NV_FALSE;
    NvU32 n, i, pass;

    devices_take();
    n = nvxnu_gpus_each(snapshot_one, list, NV_MAX_GPUS);
    for (pass = 0; pass <= 1 && found == NULL; pass++) {
        for (i = 0; i < n && found == NULL; i++) {
            const NvU8 *dev_uuid;

            (void)os_acquire_semaphore(list[i]->ldata_lock);
            dev_uuid = nv_get_cached_uuid(&list[i]->nv);
            if (dev_uuid != NULL ? os_mem_cmp(dev_uuid, uuid, GPU_UUID_LEN) == 0 : (candidate && pass == 1))
                found = list[i];
            else {
                if (dev_uuid == NULL)
                    has_missing = NV_TRUE;
                (void)os_release_semaphore(list[i]->ldata_lock);
            }
        }
        if (!candidate || !has_missing)
            break;
    }
    devices_drop();
    return found;
}

/*
 * nvidia_dev_get_uuid: open the GPU with this UUID for a kernel client (UVM), counted by the RM's reset path. May open
 * a GPU whose UUID is not cached yet, to learn it, and close it again when it is not the one.
 */
int nvidia_dev_get_uuid(const NvU8 *uuid, nvidia_stack_t *sp)
{
    nvxnu_gpu_t *g;
    int rc = 0;

    (void)sp;
    g = find_uuid_locked(uuid, NV_TRUE);
    while (g != NULL) {
        const NvU8 *dev_uuid;

        rc = open_locked(g);
        if (rc != 0)
            goto out;
        dev_uuid = nv_get_cached_uuid(&g->nv);  /* always present after a successful open */
        if (dev_uuid != NULL && os_mem_cmp(dev_uuid, uuid, GPU_UUID_LEN) == 0)
            break;
        close_locked(g);
        (void)os_release_semaphore(g->ldata_lock);
        if (dev_uuid == NULL) {
            /* Linux WARNs and asks again, and would find the same GPU forever: stop instead. */
            NV_DEV_PRINTF(NV_DBG_ERRORS, &g->nv, "no UUID after open; not the GPU UVM asked for\n");
            return -NVXNU_ENODEV;
        }
        g = find_uuid_locked(uuid, NV_TRUE);
    }
    if (g != NULL) {
        rc = 0;
        if (rm_set_external_kernel_client_count(NULL, &g->nv, NV_TRUE) != NV_OK)
            NV_DEV_PRINTF(NV_DBG_ERRORS, &g->nv, "external kernel client count not raised\n");
    } else {
        rc = -NVXNU_ENODEV;
    }
out:
    if (g != NULL)
        (void)os_release_semaphore(g->ldata_lock);
    return rc;
}

/* nvidia_dev_put_uuid: after nvidia_dev_get_uuid. */
void nvidia_dev_put_uuid(const NvU8 *uuid, nvidia_stack_t *sp)
{
    nvxnu_gpu_t *g = find_uuid_locked(uuid, NV_FALSE);

    (void)sp;
    if (g == NULL)
        return;
    close_locked(g);
    if (rm_set_external_kernel_client_count(NULL, &g->nv, NV_FALSE) != NV_OK)
        NV_DEV_PRINTF(NV_DBG_ERRORS, &g->nv, "external kernel client count not lowered\n");
    (void)os_release_semaphore(g->ldata_lock);
}

/* nvidia_dev_block_gc6/unblock_gc6: UVM keeps the GPU out of GC6 while it has it registered. */
int nvidia_dev_block_gc6(const NvU8 *uuid, nvidia_stack_t *sp)
{
    nvxnu_gpu_t *g = find_uuid_locked(uuid, NV_FALSE);
    int rc = 0;

    (void)sp;
    if (g == NULL)
        return -NVXNU_ENODEV;
    if (rm_ref_dynamic_power(NULL, &g->nv, NV_DYNAMIC_PM_FINE) != NV_OK)
        rc = -NVXNU_EINVAL;
    (void)os_release_semaphore(g->ldata_lock);
    return rc;
}

int nvidia_dev_unblock_gc6(const NvU8 *uuid, nvidia_stack_t *sp)
{
    nvxnu_gpu_t *g = find_uuid_locked(uuid, NV_FALSE);

    (void)sp;
    if (g == NULL)
        return -NVXNU_ENODEV;
    rm_unref_dynamic_power(NULL, &g->nv, NV_DYNAMIC_PM_FINE);
    (void)os_release_semaphore(g->ldata_lock);
    return 0;
}

/* nvidia_dev_get_pci_info (nv-pci.c), NVGRM's half: the device and its DMA window, read under ldata_lock. */
int nvxnu_uvm_gpu_dma(const unsigned char *uuid, void **os_device, unsigned long long *dma_start,
                      unsigned long long *dma_limit)
{
    nvxnu_gpu_t *g = find_uuid_locked(uuid, NV_FALSE);

    if (g == NULL)
        return -NVXNU_ENODEV;
    *os_device = g->dma_dev.os_device;
    *dma_start = g->dma_dev.addressable_range.start;
    *dma_limit = g->dma_dev.addressable_range.limit;
    (void)os_release_semaphore(g->ldata_lock);
    return 0;
}

/* nv.c: the RM's requests to UVM (os.c). Without nvidia-uvm linked, src/nvxnu_uvm_absent.c answers as Linux built
 * without NV_UVM_ENABLE: nothing to do, and draining P2P is not supported. */
void NV_API_CALL nv_schedule_uvm_isr(nv_state_t *nv)
{
    const NvU8 *uuid = nv_get_cached_uuid(nv);

    if (uuid != NULL)  /* see gpu_interrupt */
        (void)nv_uvm_event_interrupt(uuid);
}

NV_STATUS NV_API_CALL nv_schedule_uvm_drain_p2p(NvU8 *pUuid)
{
    return nv_uvm_drain_P2P(pUuid);
}

void NV_API_CALL nv_schedule_uvm_resume_p2p(NvU8 *pUuid)
{
    (void)nv_uvm_resume_P2P(pUuid);
}
