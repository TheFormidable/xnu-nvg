/*
 * D-K14 for K0f: the module's and each GPU's life (src/nvxnu_device.c), against Linux's order of rm_* calls and its
 * failure unwinding (kernel-open/nvidia/nv.c and nv-pci.c, observed, not copied).
 *
 * The rm_* functions below are test-only recorders: each one writes its name to a trace and returns what the test
 * asks for. They stand for the RM's entry points so the layer's sequence can be checked; nothing simulates a GPU or
 * the RM. The PCI device is a fixture (nvxnu_host_pci_info), and an interrupt is the handler called on the test's
 * thread the way the work loop would call it.
 */
#include "os-interface.h"
#include "nv.h"
#include "nv-reg.h"
#include "nvxnu_internal.h"
#include "nvxnu_state.h"
#include "nvxnu_glue.h"
#include "nvxnu_uvm.h"
#include <stdio.h>
#include <string.h>

extern struct nvxnu_pci_info nvxnu_host_pci_info;
extern int nvxnu_host_pci_enabled, nvxnu_host_pci_master, nvxnu_host_irq_none, nvxnu_host_irq_live;
extern unsigned long long nvxnu_host_console_phys;
extern char nvxnu_host_log[];
extern size_t nvxnu_host_log_len;
extern int nvxnu_test_enable_msi;
extern int nvxnu_host_pci_flr_count, nvxnu_host_k1_flr, nvxnu_host_k1_level;
extern int nvxnu_host_booting_left, nvxnu_host_fw_stat_calls;
int nvxnu_host_irq_fire(void);
extern int nvxnu_host_irq_kicks;
void nvxnu_test_rmt(int *pass, int *fail, void *device);
void nvxnu_test_modeset(int *pass, int *fail, void *device);  /* test_modeset.c: NVGDisplay boundary */
void nvxnu_test_ddc(int *pass, int *fail, void *device);      /* test_ddc.c: DDC/CI (PB13) */
int  nvxnu_test_ext_clients(void);  /* test_rmt.c's recorder of rm_set_external_kernel_client_count */
int  nvidia_dev_get_uuid(const NvU8 *uuid, nvidia_stack_t *sp);
void nvidia_dev_put_uuid(const NvU8 *uuid, nvidia_stack_t *sp);
int  nvidia_dev_block_gc6(const NvU8 *uuid, nvidia_stack_t *sp);
int  nvidia_dev_unblock_gc6(const NvU8 *uuid, nvidia_stack_t *sp);
extern NvBool nv_ats_supported, nv_non_ats_device_present;
extern NvU32 NVreg_GpuInitOnProbe, NVreg_EnableNUMA, NVreg_ExcludeAllGpus;
extern char *NVreg_ExcludedGpus;

/* --- recorders -------------------------------------------------------------------------------------------------- */
static char trace[2048];
static const char *fail_name;   /* the recorder that reports failure */
static NvU32 isr_need_bh, isr_faults;
static int isr_saw_isr = -1, bh_could_sleep = -1, bh_unlocked_runs, bh_unlocked_on_caller;
static unsigned long long test_thread;

static void rec(const char *n)
{
    if (strlen(trace) + strlen(n) + 2 < sizeof(trace)) {
        strcat(trace, n);
        strcat(trace, " ");
    }
}
static int fails(const char *n) { return fail_name != NULL && strcmp(fail_name, n) == 0; }

NvBool NV_API_CALL rm_init_rm(nvidia_stack_t *sp) { (void)sp; rec("init_rm"); return !fails("init_rm"); }
void NV_API_CALL rm_shutdown_rm(nvidia_stack_t *sp) { (void)sp; rec("shutdown_rm"); }
NvBool NV_API_CALL rm_init_event_locks(nvidia_stack_t *sp, nv_state_t *nv)
{ (void)sp; (void)nv; rec("event_locks"); return !fails("event_locks"); }
void NV_API_CALL rm_destroy_event_locks(nvidia_stack_t *sp, nv_state_t *nv) { (void)sp; (void)nv; rec("destroy_locks"); }
NvBool NV_API_CALL rm_wait_for_bar_firewall(nvidia_stack_t *sp, NvU32 d, NvU8 b, NvU8 s, NvU8 f, NvU16 dev, NvU16 sub)
{ (void)sp; (void)d; (void)b; (void)s; (void)f; (void)dev; (void)sub; rec("firewall"); return !fails("firewall"); }
NvBool NV_API_CALL rm_is_supported_pci_device(NvU8 cls, NvU8 sub, NvU16 v, NvU16 d, NvU16 sv, NvU16 sd, NvBool w)
{
    (void)v; (void)d; (void)sv; (void)sd; (void)w;
    rec("supported_pci");
    return cls == 0x03 && sub == 0x00 && !fails("supported_pci");
}
NV_STATUS NV_API_CALL rm_is_supported_device(nvidia_stack_t *sp, nv_state_t *nv)
{ (void)sp; (void)nv; rec("supported_dev"); return fails("supported_dev") ? NV_ERR_NOT_SUPPORTED : NV_OK; }
NvBool NV_API_CALL rm_init_private_state(nvidia_stack_t *sp, nv_state_t *nv)
{ (void)sp; (void)nv; rec("init_private"); return !fails("init_private"); }
void NV_API_CALL rm_free_private_state(nvidia_stack_t *sp, nv_state_t *nv) { (void)sp; (void)nv; rec("free_private"); }
void NV_API_CALL rm_init_dynamic_power_management(nvidia_stack_t *sp, nv_state_t *nv, NvBool pr3)
{ (void)sp; (void)nv; rec(pr3 ? "dpm_init:pr3" : "dpm_init"); }
void NV_API_CALL rm_cleanup_dynamic_power_management(nvidia_stack_t *sp, nv_state_t *nv)
{ (void)sp; (void)nv; rec("dpm_cleanup"); }
void NV_API_CALL rm_enable_dynamic_power_management(nvidia_stack_t *sp, nv_state_t *nv)
{ (void)sp; (void)nv; rec("dpm_enable"); }
const char *NV_API_CALL rm_get_device_name(NvU16 d, NvU16 sv, NvU16 sd) { (void)d; (void)sv; (void)sd; return "Unknown"; }
const NvU8 *NV_API_CALL rm_get_gpu_uuid_raw(nvidia_stack_t *sp, nv_state_t *nv) { (void)sp; (void)nv; rec("uuid_raw"); return NULL; }
char *NV_API_CALL rm_get_gpu_uuid(nvidia_stack_t *sp, nv_state_t *nv)
{
    char *u = NULL;
    (void)sp; (void)nv;
    rec("uuid");
    if (os_alloc_mem((void **)&u, 16) != NV_OK)
        return NULL;
    memcpy(u, "GPU-test", 9);
    return u;
}
NV_STATUS NV_API_CALL rm_exclude_adapter(nvidia_stack_t *sp, nv_state_t *nv) { (void)sp; (void)nv; rec("exclude"); return NV_OK; }
char *NV_API_CALL rm_remove_spaces(const char *in)
{
    char *out = NULL, *o;
    if (os_alloc_mem((void **)&out, (NvU32)strlen(in) + 1) != NV_OK)
        return NULL;
    for (o = out; *in; in++)
        if (*in != ' ')
            *o++ = *in;
    *o = '\0';
    return out;
}
void NV_API_CALL rm_set_rm_firmware_requested(nvidia_stack_t *sp, nv_state_t *nv) { (void)sp; (void)nv; rec("fw_requested"); }
void NV_API_CALL rm_notify_gpu_addition(nvidia_stack_t *sp, nv_state_t *nv) { (void)sp; (void)nv; rec("notify_add"); }
void NV_API_CALL rm_notify_gpu_removal(nvidia_stack_t *sp, nv_state_t *nv) { (void)sp; (void)nv; rec("notify_remove"); }
void NV_API_CALL rm_check_for_gpu_surprise_removal(nvidia_stack_t *sp, nv_state_t *nv) { (void)sp; (void)nv; rec("surprise"); }
NV_STATUS NV_API_CALL rm_ref_dynamic_power(nvidia_stack_t *sp, nv_state_t *nv, nv_dynamic_power_mode_t m)
{
    (void)sp; (void)nv;
    rec(m == NV_DYNAMIC_PM_FINE ? "ref:F" : "ref:C");
    return fails("ref") ? NV_ERR_GENERIC : NV_OK;
}
void NV_API_CALL rm_unref_dynamic_power(nvidia_stack_t *sp, nv_state_t *nv, nv_dynamic_power_mode_t m)
{ (void)sp; (void)nv; rec(m == NV_DYNAMIC_PM_FINE ? "unref:F" : "unref:C"); }
static int init_gets_gsp_fw;  /* the stub plays an RmInitAdapter that fetched the GSP firmware (D-K27) */
NvBool NV_API_CALL rm_init_adapter(nvidia_stack_t *sp, nv_state_t *nv)
{
    (void)sp;
    rec("init_adapter");
    if (init_gets_gsp_fw)
        ((nvxnu_gpu_t *)nv)->gsp_fw_given = NV_TRUE;
    return !fails("init_adapter");
}
void NV_API_CALL rm_disable_adapter(nvidia_stack_t *sp, nv_state_t *nv) { (void)sp; (void)nv; rec("disable_adapter"); }
void NV_API_CALL rm_shutdown_adapter(nvidia_stack_t *sp, nv_state_t *nv) { (void)sp; (void)nv; rec("shutdown_adapter"); }
static NV_STATUS pm_status = NV_OK;
NV_STATUS NV_API_CALL rm_power_management(nvidia_stack_t *sp, nv_state_t *nv, nv_pm_action_t a)
{ (void)sp; (void)nv; rec(a == NV_PM_ACTION_STANDBY ? "pm:standby" : a == NV_PM_ACTION_RESUME ? "pm:resume" : "pm:?"); return pm_status; }
NV_STATUS NV_API_CALL rm_stop_user_channels(nvidia_stack_t *sp, nv_state_t *nv) { (void)sp; (void)nv; rec("stop_channels"); return NV_OK; }
NV_STATUS NV_API_CALL rm_restart_user_channels(nvidia_stack_t *sp, nv_state_t *nv) { (void)sp; (void)nv; rec("restart_channels"); return NV_OK; }
void NV_API_CALL rm_request_dnotifier_state(nvidia_stack_t *sp, nv_state_t *nv) { (void)sp; (void)nv; rec("dnotifier"); }
NvBool NV_API_CALL rm_is_device_sequestered(nvidia_stack_t *sp, nv_state_t *nv) { (void)sp; (void)nv; rec("sequestered"); return NV_FALSE; }
void NV_API_CALL rm_i2c_remove_adapters(nvidia_stack_t *sp, nv_state_t *nv) { (void)sp; (void)nv; rec("i2c_remove"); }
void NV_API_CALL rm_disable_gpu_state_persistence(nvidia_stack_t *sp, nv_state_t *nv) { (void)sp; (void)nv; rec("persist_off"); }
NV_STATUS NV_API_CALL rm_gpu_handle_mmu_faults(nvidia_stack_t *sp, nv_state_t *nv, NvU32 *n)
{ (void)sp; (void)nv; rec("faults"); *n = isr_faults; return NV_OK; }
NvBool NV_API_CALL rm_isr(nvidia_stack_t *sp, nv_state_t *nv, NvU32 *need_bh)
{
    (void)sp; (void)nv;
    rec("isr");
    isr_saw_isr = nvxnu_kpi_thread_in_isr() && !os_semaphore_may_sleep();
    *need_bh = isr_need_bh;
    return NV_TRUE;
}
void NV_API_CALL rm_isr_bh(nvidia_stack_t *sp, nv_state_t *nv)
{ (void)sp; (void)nv; rec("isr_bh"); bh_could_sleep = os_semaphore_may_sleep(); }
void NV_API_CALL rm_isr_bh_unlocked(nvidia_stack_t *sp, nv_state_t *nv)
{
    (void)sp; (void)nv;
    bh_unlocked_runs++;
    bh_unlocked_on_caller = (nvxnu_kpi_thread_id() == test_thread);
}

/* K-UVM U2: what the UVM backend gives the device layer (kernel/uvm/glue with nvidia-uvm linked, else
 * src/nvxnu_uvm_absent.c), recorded */
static NvU32 uvm_isr_status = NV_ERR_NO_INTR_PENDING;
int nvxnu_uvm_layer_init(void) { rec("uvm_init"); return fails("uvm_init") ? -12 : 0; }
void nvxnu_uvm_layer_exit(void) { rec("uvm_exit"); }
unsigned int nv_uvm_event_interrupt(const unsigned char *uuid) { (void)uuid; rec("uvm_isr"); return uvm_isr_status; }
unsigned int nv_uvm_drain_P2P(const unsigned char *uuid) { (void)uuid; rec("uvm_drain"); return NV_OK; }
unsigned int nv_uvm_resume_P2P(const unsigned char *uuid) { (void)uuid; rec("uvm_resume"); return NV_OK; }

/* --- the fixture: an NVIDIA display controller with Linux's usual BAR layout ------------------------------------ */
static void fixture(void)
{
    struct nvxnu_pci_info *p = &nvxnu_host_pci_info;

    memset(p, 0, sizeof(*p));
    p->bus = 1;
    p->vendor = 0x10de; p->device = 0x2d83; p->subsystem_vendor = 0x10de; p->subsystem_device = 0x1234;
    p->class_code = 0x030000;
    p->irq_line = 11; p->has_msi = 1;
    p->bar[0].phys = 0xf0000000ull;   p->bar[0].size = 16ull << 20;                                 /* registers */
    p->bar[1].phys = 0x4000000000ull; p->bar[1].size = 8ull << 30; p->bar[1].flags = NVXNU_BAR_64 | NVXNU_BAR_PREFETCH;
    p->bar[3].phys = 0x4200000000ull; p->bar[3].size = 32ull << 20; p->bar[3].flags = NVXNU_BAR_64 | NVXNU_BAR_PREFETCH;
    p->bar[5].phys = 0x3000;          p->bar[5].size = 128;         p->bar[5].flags = NVXNU_BAR_IO;
}

static void reset(void)
{
    trace[0] = '\0';
    fail_name = NULL;
    nvxnu_host_log_len = 0;
    nvxnu_host_log[0] = '\0';
}

#define T_CHECK(cond, what) do { if (cond) (*pass)++; else { (*fail)++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, what); } } while (0)
#define T_TRACE(expect) do { if (strcmp(trace, expect) == 0) (*pass)++; else { (*fail)++; \
        printf("FAIL %s:%d trace\n  got:  %s\n  want: %s\n", __FILE__, __LINE__, trace, expect); } } while (0)

void nvxnu_test_device(int *pass, int *fail)
{
    static int dev_token;
    void *os_device = &dev_token;
    static char excluded[] = "GPU-aaaa, GPU-test", other[] = "GPU-other";
    nvxnu_gpu_t *g;
    void *d;
    NvU32 saved;

    test_thread = nvxnu_kpi_thread_id();
    NVreg_EnableNUMA = 0;
    NVreg_GpuInitOnProbe = NV_GPU_INIT_ON_PROBE_AUTO;
    nvxnu_test_enable_msi = 1;

    /* module: rm_init_rm, then the control device's locks (nv_module_init, nv_module_state_init) */
    reset();
    T_CHECK(nvxnu_device_probe(os_device) == NULL, "no probe before the module starts");
    fail_name = "init_rm";
    T_CHECK(nvxnu_module_start() == -1, "rm_init_rm failure fails the start");
    T_TRACE("init_rm ");
    T_CHECK(nvxnu_layer_init() == 0, "layer usable again after a failed start");
    reset();
    fail_name = "uvm_init";  /* nv_uvm_init failing fails the module, after the module state (nvidia_init_module) */
    T_CHECK(nvxnu_module_start() == -1, "nv_uvm_init failure fails the start");
    T_TRACE("init_rm event_locks uvm_init destroy_locks shutdown_rm ");
    T_CHECK(nvxnu_layer_init() == 0, "layer usable again after a failed start");
    reset();
    T_CHECK(nvxnu_module_start() == 0, "module start");
    T_TRACE("init_rm event_locks uvm_init ");
    T_CHECK(nvxnu_module_start() == 0, "second start is a no-op");

    /* probe, AUTO init-on-probe on a PCI GPU: the device starts during its probe (nv_pci_probe_body) */
    fixture();
    nvxnu_host_console_phys = 0x4000000000ull + 0x100000;
    reset();
    d = nvxnu_device_probe(os_device);
    g = d;
    T_CHECK(d != NULL, "probe");
    T_TRACE("firewall supported_pci event_locks supported_dev init_private dpm_init uuid_raw fw_requested uuid "
            "ref:C init_adapter uuid_raw dnotifier unref:F notify_add dpm_enable ");
    if (g == NULL)
        return;
    T_CHECK(g->minor == 0 && nv_get_dev_minor(&g->nv) == 0, "first minor");
    T_CHECK(g->nv.regs == &g->nv.bars[NV_GPU_BAR_INDEX_REGS] && g->nv.regs->offset == 0x10 &&
            g->nv.regs->cpu_address == 0xf0000000ull && g->nv.regs->size == (16ull << 20), "registers from BAR0");
    T_CHECK(g->nv.fb == &g->nv.bars[NV_GPU_BAR_INDEX_FB] && g->nv.fb->offset == 0x14 &&
            g->nv.fb->cpu_address == 0x4000000000ull && g->nv.fb->size == (8ull << 30), "framebuffer from BAR1");
    T_CHECK(g->nv.bars[NV_GPU_BAR_INDEX_IMEM].offset == 0x1c &&
            g->nv.bars[NV_GPU_BAR_INDEX_IMEM].cpu_address == 0x4200000000ull, "instance memory from BAR3, skipping halves");
    T_CHECK(g->nv.pci_info.vendor_id == 0x10de && g->nv.pci_info.device_id == 0x2d83 && g->nv.subsystem_id == 0x1234 &&
            g->nv.pci_info.bus == 1 && g->nv.handle == os_device && g->nv.os_state == g, "identity");
    T_CHECK(g->nv.interrupt_line == 11 && (g->nv.flags & NV_FLAG_USES_MSI), "MSI when EnableMSI=1");
    T_CHECK(g->nv.primary_vga == NV_TRUE, "boot console inside BAR1: primary");
    T_CHECK(g->nv.flags & NV_FLAG_INITIALIZED, "started at probe");
    T_CHECK(nvxnu_host_pci_enabled && nvxnu_host_pci_master == 1 && nvxnu_host_irq_live == 1, "enabled, master, IRQ");
    T_CHECK(nv_get_adapter_state(0, 1, 0) == &g->nv, "listed once probed");
    T_CHECK(g->nv.dma_dev->addressable_range.limit == 0xffffffffull, "32-bit DMA until the RM widens it");
    T_CHECK(nv_non_ats_device_present == NV_TRUE && nv_ats_supported == NV_FALSE, "a non-ATS GPU was probed");

    /* interrupts: top half marked as ISR; the locked bottom half right after on the same thread, able to sleep;
     * MMU faults alone go to the unlocked bottom half on the GPU's queue */
    reset();
    isr_need_bh = 1; isr_faults = 0;
    T_CHECK(nvxnu_host_irq_fire() == 1, "interrupt delivered");
    T_TRACE("faults isr isr_bh ");
    T_CHECK(isr_saw_isr == 1 && bh_could_sleep == 1, "rm_isr atomic, rm_isr_bh may sleep");
    reset();
    isr_need_bh = 0; isr_faults = 2;
    (void)nvxnu_host_irq_fire();
    T_CHECK(os_flush_work_queue(g->bh_q, NV_FALSE) == NV_OK, "flush the bottom-half queue");
    T_CHECK(bh_unlocked_runs == 1 && bh_unlocked_on_caller == 0, "unlocked bottom half on its own thread");
    T_TRACE("faults isr ");
    T_CHECK(g->irq_total == 2, "interrupts counted");
    isr_faults = 0;
    /* ISR fence: an interrupt during an RM alloc/free is set aside and runs once when the last call leaves */
    reset();
    isr_need_bh = 0;
    nvxnu_isr_fence_enter();
    nvxnu_isr_fence_enter();
    (void)nvxnu_host_irq_fire();
    T_CHECK(g->irq_total == 2 && nvxnu_host_irq_kicks == 0, "interrupt set aside inside the fence");
    nvxnu_isr_fence_exit();
    T_CHECK(g->irq_total == 2 && nvxnu_host_irq_kicks == 0, "still aside while a call is in");
    nvxnu_isr_fence_exit();
    T_CHECK(g->irq_total == 3 && nvxnu_host_irq_kicks == 1, "run once when the fence opens");
    T_TRACE("faults isr ");
    nvxnu_isr_fence_enter();
    nvxnu_isr_fence_exit();
    T_CHECK(nvxnu_host_irq_kicks == 1, "no kick without a set-aside interrupt");
    /* K-UVM: once the GPU has a UUID, UVM's top half runs before rm_isr (nvidia_isr), and the RM's requests reach UVM */
    {
        static const NvU8 u[GPU_UUID_LEN] = { 0x47, 0x50, 0x55, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13 };
        NvU8 copy[GPU_UUID_LEN];

        memcpy(g->nv.nv_uuid_cache.uuid, u, sizeof(u));
        g->nv.nv_uuid_cache.valid = NV_TRUE;
        reset();
        uvm_isr_status = NV_OK;
        (void)nvxnu_host_irq_fire();
        T_TRACE("faults uvm_isr isr ");
        uvm_isr_status = NV_ERR_NO_INTR_PENDING;
        reset();
        memcpy(copy, u, sizeof(u));
        nv_schedule_uvm_isr(&g->nv);
        T_CHECK(nv_schedule_uvm_drain_p2p(copy) == NV_OK, "drain P2P reaches UVM");
        nv_schedule_uvm_resume_p2p(copy);
        T_TRACE("uvm_isr uvm_drain uvm_resume ");
        g->nv.nv_uuid_cache.valid = NV_FALSE;
    }

    /* open and close with init-on-probe: no start, no stop (nv_open_device, nv_close_device) */
    reset();
    T_CHECK(nvxnu_device_open(d) == 0 && g->usage_count == 1, "open");
    T_TRACE("sequestered ");
    nvxnu_device_close(d);
    T_CHECK(g->usage_count == 0 && (g->nv.flags & NV_FLAG_INITIALIZED), "last close keeps a probe-started GPU");
    T_CHECK(nvxnu_device_open(NULL) == 0, "control device opens without a start");
    nvxnu_device_close(NULL);

    /* system sleep (nvidia_suspend/nvidia_resume with every VRAM allocation kept): NVKMS, user channels, RM standby,
     * interrupt off; on wake the GPU must answer, then RM resume, channels, NVKMS */
    g->nv.preserve_vidmem_allocations = NV_TRUE;
    dev_token = 0x10de;  /* the fixture's handle doubles as config space: vendor at 0 */
    reset();
    T_CHECK(nvxnu_device_suspend(d) == 0, "suspend");
    T_TRACE("stop_channels pm:standby ");
    T_CHECK((g->nv.flags & NV_FLAG_SUSPENDED) && nvxnu_host_irq_live == 1, "suspended");
    reset();
    T_CHECK(nvxnu_device_suspend(d) == 0, "a second suspend does nothing");
    T_TRACE("");
    reset();
    T_CHECK(nvxnu_device_resume(d) == 0, "resume");
    T_TRACE("pm:resume restart_channels ");
    T_CHECK(!(g->nv.flags & NV_FLAG_SUSPENDED), "running again");
    reset();
    T_CHECK(nvxnu_device_resume(d) == 0, "a resume without a suspend does nothing");
    T_TRACE("");
    /* a GPU that does not answer after the wake is lost: no RM resume, still suspended, the RMT gate open */
    reset();
    (void)nvxnu_device_suspend(d);
    dev_token = -1;
    T_CHECK(nvxnu_device_resume(d) != 0, "lost GPU");
    dev_token = 0;
    T_TRACE("stop_channels pm:standby ");
    T_CHECK(g->nv.flags & NV_FLAG_SUSPENDED, "lost stays suspended");
    nvxnu_pm_enter();  /* would block for ever if the gate stayed closed */
    nvxnu_pm_leave();
    g->nv.flags &= ~NV_FLAG_SUSPENDED;
    g->nv.preserve_vidmem_allocations = NV_FALSE;

    /* remove (nv_pci_remove_helper) */
    reset();
    nvxnu_device_remove(d);
    T_TRACE("notify_remove surprise ref:F disable_adapter shutdown_adapter unref:C dpm_cleanup destroy_locks "
            "i2c_remove free_private ");
    T_CHECK(nvxnu_host_irq_live == 0 && nvxnu_host_pci_master == 0, "interrupt released, bus mastering off");
    T_CHECK(nv_get_adapter_state(0, 1, 0) == NULL, "no longer listed");

    /* probe declines and failures unwind like Linux */
    reset();
    nvxnu_host_pci_info.class_code = 0x040300;  /* an audio function */
    T_CHECK(nvxnu_device_probe(os_device) == NULL, "not a display controller");
    T_TRACE("firewall supported_pci ");
    fixture();
    reset();
    nvxnu_host_pci_info.irq_line = 0; nvxnu_host_pci_info.has_msi = 0;
    T_CHECK(nvxnu_device_probe(os_device) == NULL, "no interrupt at all");
    T_CHECK(strstr(nvxnu_host_log, "Can't find an IRQ") != NULL, "says why");
    T_CHECK(nvxnu_host_pci_master == 0, "nothing left enabled");
    fixture();
    reset();
    fail_name = "init_private";
    T_CHECK(nvxnu_device_probe(os_device) == NULL, "rm_init_private_state failure");
    T_TRACE("firewall supported_pci event_locks supported_dev init_private destroy_locks ");
    reset();
    nvxnu_host_pci_info.bar[1].flags = 0;  /* a 32-bit BAR1 makes the empty slot 2 invalid */
    T_CHECK(nvxnu_device_probe(os_device) == NULL, "invalid BAR");
    T_TRACE("firewall supported_pci event_locks supported_dev init_private free_private destroy_locks ");
    T_CHECK(strstr(nvxnu_host_log, "BAR2 is 0M @ 0x0") != NULL, "names the BAR");
    fixture();

    /* FORCE_OFF: the first open starts the device, the last close stops it */
    NVreg_GpuInitOnProbe = NV_GPU_INIT_ON_PROBE_FORCE_OFF;
    nvxnu_test_enable_msi = 0;
    nvxnu_host_console_phys = 0;
    reset();
    d = nvxnu_device_probe(os_device);
    g = d;
    T_CHECK(d != NULL && g->minor == 0, "probe without start reuses minor 0");
    T_TRACE("firewall supported_pci event_locks supported_dev init_private dpm_init uuid_raw fw_requested uuid "
            "notify_add dpm_enable ");
    if (g == NULL)
        return;
    T_CHECK(!(g->nv.flags & NV_FLAG_INITIALIZED) && nvxnu_host_irq_live == 0, "not started");
    T_CHECK(g->nv.primary_vga == NV_FALSE, "no boot console: not primary");

    /* K-UVM: nvidia_dev_*_uuid (nv.c), as nv_uvm_interface.c registers a GPU with UVM */
    {
        static const NvU8 u[GPU_UUID_LEN] = { 0x47, 0x50, 0x55, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13 };
        static const NvU8 v[GPU_UUID_LEN] = { 0x47, 0x50, 0x55, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9 };
        int ext0 = nvxnu_test_ext_clients();
        unsigned long long start = 1, limit = 0;
        void *osd = NULL;

        /* no UUID cached: the GPU is the candidate, opened to learn it; still none after the open (this recorder of
         * rm_get_gpu_uuid_raw caches nothing), so it is closed again and the lookup fails instead of looping */
        reset();
        T_CHECK(nvidia_dev_get_uuid(u, NULL) == -NVXNU_ENODEV && g->usage_count == 0, "candidate without a UUID");
        T_TRACE("ref:C init_adapter uuid_raw dnotifier unref:F ref:F disable_adapter shutdown_adapter unref:C ");
        T_CHECK(nvidia_dev_block_gc6(u, NULL) == -NVXNU_ENODEV, "find_uuid ignores a GPU without a UUID");
        memcpy(g->nv.nv_uuid_cache.uuid, u, sizeof(u));
        g->nv.nv_uuid_cache.valid = NV_TRUE;
        reset();
        T_CHECK(nvidia_dev_get_uuid(u, NULL) == 0 && g->usage_count == 1, "get by UUID opens the GPU");
        T_TRACE("ref:C init_adapter uuid_raw dnotifier unref:F ");
        T_CHECK(nvxnu_test_ext_clients() == ext0 + 1, "counted as an external kernel client");
        T_CHECK(nvidia_dev_get_uuid(v, NULL) == -NVXNU_ENODEV, "another UUID is not found");
        reset();
        T_CHECK(nvidia_dev_block_gc6(u, NULL) == 0 && nvidia_dev_unblock_gc6(u, NULL) == 0, "GC6 blocked and unblocked");
        T_TRACE("ref:F unref:F ");
        T_CHECK(nvidia_dev_block_gc6(v, NULL) == -NVXNU_ENODEV && nvidia_dev_unblock_gc6(v, NULL) == -NVXNU_ENODEV,
                "GC6 of an unknown UUID");
        T_CHECK(nvxnu_uvm_gpu_dma(u, &osd, &start, &limit) == 0 && osd == os_device && start == 0 &&
                limit == g->nv.dma_dev->addressable_range.limit, "the GPU's DMA device and window");
        T_CHECK(nvxnu_uvm_gpu_dma(v, &osd, &start, &limit) == -NVXNU_ENODEV, "no DMA device for an unknown UUID");
        reset();
        nvidia_dev_put_uuid(u, NULL);
        T_TRACE("ref:F disable_adapter shutdown_adapter unref:C ");
        T_CHECK(g->usage_count == 0 && nvxnu_test_ext_clients() == ext0, "put closes and uncounts");
        nvidia_dev_put_uuid(v, NULL);
        T_CHECK(g->usage_count == 0, "put of an unknown UUID does nothing");
        g->nv.nv_uuid_cache.valid = NV_FALSE;
    }
    reset();
    T_CHECK(nvxnu_device_open(d) == 0, "first open");
    T_TRACE("ref:C init_adapter uuid_raw dnotifier unref:F ");
    T_CHECK(!(g->nv.flags & NV_FLAG_USES_MSI) && nvxnu_host_irq_live == 1, "line interrupt without EnableMSI");
    reset();
    T_CHECK(nvxnu_device_open(d) == 0 && g->usage_count == 2, "second open");
    T_TRACE("sequestered ");
    nvxnu_device_close(d);
    reset();
    nvxnu_device_close(d);
    T_TRACE("ref:F disable_adapter shutdown_adapter unref:C ");
    T_CHECK(nvxnu_host_irq_live == 0 && g->bh_q == NULL, "stopped: interrupt and queue gone");
    reset();
    nvxnu_device_close(d);
    T_CHECK(strstr(nvxnu_host_log, "close unopened minor device 0") != NULL, "unbalanced close is reported");

    /* a failed start unwinds and the open reports EIO */
    reset();
    fail_name = "init_adapter";
    T_CHECK(nvxnu_device_open(d) == -NVXNU_EIO && g->usage_count == 0, "rm_init_adapter failure");
    T_TRACE("ref:C init_adapter unref:C ");
    T_CHECK(nvxnu_host_irq_live == 0 && g->bh_q == NULL, "unwound");
    T_CHECK(nvxnu_host_pci_flr_count == 0, "no FLR by default, as Linux");
    /* D-K25: with xnvg=1 and xnvgflr=1 a failed start resets the function, so the next open finds WPR2 down */
    reset();
    nvxnu_host_k1_level = 1;
    nvxnu_host_k1_flr = 1;
    fail_name = "init_adapter";
    T_CHECK(nvxnu_device_open(d) == -NVXNU_EIO && nvxnu_host_pci_flr_count == 0,
            "xnvgflr=1, failure before the GSP firmware was fetched: no FLR (it would only blank the console)");
    reset();
    fail_name = "init_adapter";
    init_gets_gsp_fw = 1;
    T_CHECK(nvxnu_device_open(d) == -NVXNU_EIO && nvxnu_host_pci_flr_count == 1,
            "xnvgflr=1, failure after the GSP firmware was fetched: FLR");
    T_CHECK(!(g->nv.flags & NV_FLAG_TRIGGER_FLR), "the request is consumed");
    reset();
    nvxnu_host_k1_flr = 0;
    fail_name = "init_adapter";
    T_CHECK(nvxnu_device_open(d) == -NVXNU_EIO && nvxnu_host_pci_flr_count == 1, "xnvgflr absent: none");
    init_gets_gsp_fw = 0;
    nvxnu_host_k1_level = 0;
    /* D-K27: early in the boot an open waits for the firmware volume, then goes on */
    reset();
    nvxnu_host_booting_left = 3;
    nvxnu_host_fw_stat_calls = 0;
    fail_name = "init_adapter";
    T_CHECK(nvxnu_device_open(d) == -NVXNU_EIO, "open after the wait");
    T_CHECK(nvxnu_host_fw_stat_calls >= 2 && nvxnu_host_booting_left == 0, "it polled while the boot window lasted");
    T_CHECK(strstr(nvxnu_host_log, "waits for the firmware volume") != NULL, "and said so");
    reset();
    nvxnu_host_fw_stat_calls = 0;
    fail_name = "init_adapter";
    T_CHECK(nvxnu_device_open(d) == -NVXNU_EIO && nvxnu_host_fw_stat_calls == 0, "after the boot window: no wait, no lookup");
    reset();
    nvxnu_host_irq_none = 1;
    T_CHECK(nvxnu_device_open(d) == -NVXNU_EIO, "no interrupt source");
    T_TRACE("ref:C unref:C ");
    nvxnu_host_irq_none = 0;
    reset();
    nvxnu_device_remove(d);
    T_TRACE("notify_remove surprise dpm_cleanup destroy_locks i2c_remove free_private ");

    /* exclusion: the UUID list (spaces ignored), then all GPUs */
    saved = NVreg_GpuInitOnProbe;
    NVreg_GpuInitOnProbe = NV_GPU_INIT_ON_PROBE_AUTO;
    NVreg_ExcludedGpus = excluded;
    reset();
    d = nvxnu_device_probe(os_device);
    g = d;
    T_CHECK(d != NULL && (g->nv.flags & NV_FLAG_EXCLUDE), "excluded by UUID");
    T_TRACE("firewall supported_pci event_locks supported_dev init_private dpm_init uuid_raw fw_requested uuid exclude "
            "notify_add dpm_enable ");
    T_CHECK(nvxnu_device_open(d) == -NVXNU_EPERM, "excluded GPU cannot be opened");
    nvxnu_device_remove(d);
    NVreg_ExcludedGpus = other;
    reset();
    d = nvxnu_device_probe(os_device);
    T_CHECK(d != NULL && !(((nvxnu_gpu_t *)d)->nv.flags & NV_FLAG_EXCLUDE), "other UUIDs do not exclude");
    nvxnu_device_remove(d);
    NVreg_ExcludedGpus = NULL;
    NVreg_ExcludeAllGpus = 1;
    reset();
    d = nvxnu_device_probe(os_device);
    T_CHECK(d != NULL && (((nvxnu_gpu_t *)d)->nv.flags & NV_FLAG_EXCLUDE), "ExcludeAllGpus");
    T_TRACE("firewall supported_pci event_locks supported_dev init_private dpm_init uuid_raw fw_requested "
            "notify_add dpm_enable ");
    nvxnu_device_remove(d);
    NVreg_ExcludeAllGpus = 0;
    NVreg_GpuInitOnProbe = saved;

    /* RMT connections on a GPU that starts on its first open (test_rmt.c) */
    NVreg_GpuInitOnProbe = NV_GPU_INIT_ON_PROBE_FORCE_OFF;
    d = nvxnu_device_probe(os_device);
    T_CHECK(d != NULL, "probe for the RMT tests");
    if (d != NULL) {
        nvxnu_test_rmt(pass, fail, d);
        nvxnu_test_modeset(pass, fail, d);
        nvxnu_test_ddc(pass, fail, d);
        nvxnu_device_remove(d);
    }
    NVreg_GpuInitOnProbe = saved;

    /* module stop: the control device's locks, then rm_shutdown_rm */
    reset();
    nvxnu_module_stop();
    T_TRACE("uvm_exit destroy_locks shutdown_rm ");
    T_CHECK(nvxnu_device_probe(os_device) == NULL, "no probe after the module stops");
}
