/*
 * XNU layer for NVIDIA's RM (K0e): PCI configuration space, x86 port I/O and the platform questions.
 * Linux: kernel-open/nvidia/os-pci.c, nv-pci.c, nv.c, os-interface.c (behaviour observed, not copied).
 *
 * A PCI handle (os_pci_init_handle, nv->handle) is the XNU side's IOPCIDevice. Configuration space goes up to
 * 4 KiB (PCIe extended space), as Linux's NV_PCIE_CFG_MAX_OFFSET.
 */
#include "os-interface.h"
#include "nv.h"
#include "nvxnu_internal.h"
#include "nvxnu_bar1_auto.h"

#define CFG_MAX 0x1000u

void *NV_API_CALL os_pci_init_handle(NvU32 domain, NvU8 bus, NvU8 slot, NvU8 function, NvU16 *vendor, NvU16 *device)
{
    unsigned short v = 0, d = 0;
    void *h;

    if (!nvxnu_may_sleep())
        return NULL;
    h = nvxnu_kpi_pci_find(domain, bus, slot, function, &v, &d);
    if (h != NULL) {
        if (vendor) *vendor = v;
        if (device) *device = d;
    }
    return h;
}

/* Linux returns all ones and NV_ERR_NOT_SUPPORTED past the configuration space; a failed access reads as all ones
 * too (what pci_read_config_* leaves on a dead device), with NV_OK, as Linux ignores the accessor's error. */
static NV_STATUS cfg_read(void *h, NvU32 off, unsigned int size, NvU32 *v)
{
    unsigned int val;

    if (off >= CFG_MAX) {
        *v = (size == 1) ? 0xffu : (size == 2) ? 0xffffu : 0xffffffffu;
        return NV_ERR_NOT_SUPPORTED;
    }
    if (nvxnu_kpi_pci_cfg_read(h, off, size, &val) != 0)
        val = 0xffffffffu;
    *v = (size == 1) ? (val & 0xffu) : (size == 2) ? (val & 0xffffu) : val;
    return NV_OK;
}

NV_STATUS NV_API_CALL os_pci_read_byte(void *handle, NvU32 offset, NvU8 *pReturnValue)
{
    NvU32 v;
    NV_STATUS st = cfg_read(handle, offset, 1, &v);
    *pReturnValue = (NvU8)v;
    return st;
}

NV_STATUS NV_API_CALL os_pci_read_word(void *handle, NvU32 offset, NvU16 *pReturnValue)
{
    NvU32 v;
    NV_STATUS st = cfg_read(handle, offset, 2, &v);
    *pReturnValue = (NvU16)v;
    return st;
}

NV_STATUS NV_API_CALL os_pci_read_dword(void *handle, NvU32 offset, NvU32 *pReturnValue)
{
    return cfg_read(handle, offset, 4, pReturnValue);
}

NV_STATUS NV_API_CALL os_pci_write_byte(void *handle, NvU32 offset, NvU8 value)
{
    if (offset >= CFG_MAX)
        return NV_ERR_NOT_SUPPORTED;
    (void)nvxnu_kpi_pci_cfg_write(handle, offset, 1, value);
    return NV_OK;
}

NV_STATUS NV_API_CALL os_pci_write_word(void *handle, NvU32 offset, NvU16 value)
{
    if (offset >= CFG_MAX)
        return NV_ERR_NOT_SUPPORTED;
    (void)nvxnu_kpi_pci_cfg_write(handle, offset, 2, value);
    return NV_OK;
}

NV_STATUS NV_API_CALL os_pci_write_dword(void *handle, NvU32 offset, NvU32 value)
{
    if (offset >= CFG_MAX)
        return NV_ERR_NOT_SUPPORTED;
    (void)nvxnu_kpi_pci_cfg_write(handle, offset, 4, value);
    return NV_OK;
}

/* Linux can stop and remove a PCI device that fell off the bus. A kext has no KPI to remove a PCI device from the
 * IORegistry, so the honest answer is that removal is not supported, and the RM does not ask for it. */
NvBool NV_API_CALL os_pci_remove_supported(void)
{
    return NV_FALSE;
}

void NV_API_CALL os_pci_remove(void *handle)
{
    (void)handle;
    NVXNU_STUB_HIT("os_pci_remove");
}

/* Linux enables AtomicOp requests only after checking every bridge up to the root port routes them; that walk is not
 * written yet, so requester atomics stay off and the RM keeps its fallback. To revisit in K1. */
NV_STATUS NV_API_CALL os_enable_pci_req_atomics(void *handle, enum os_pci_req_atomics_type type)
{
    (void)handle; (void)type;
    return NV_ERR_NOT_SUPPORTED;
}

/* --- NVIDIA DVSEC (PCIe Designated Vendor-Specific Extended Capability, ID 0x23) ------------------------------- */

#define EXT_CAP_START 0x100u
#define EXT_CAP_MAX_ITER ((CFG_MAX - EXT_CAP_START) / 8u)  /* a capability is at least 8 bytes */

static NV_STATUS find_nvidia_dvsec(void *h, NvU16 id, NvU32 *offset, NvU32 *length)
{
    NvU32 off = EXT_CAP_START, hdr0, hdr1, hdr2, i;

    for (i = 0; i < EXT_CAP_MAX_ITER; i++) {
        if (off < EXT_CAP_START || off >= CFG_MAX || (off & 3u) != 0) {
            nv_printf(NV_DBG_ERRORS, "NVRM: Malformed PCI extended capability chain at 0x%x\n", off);
            return NV_ERR_INVALID_OFFSET;
        }
        if (nvxnu_kpi_pci_cfg_read(h, off, 4, &hdr0) != 0)
            return NV_ERR_INVALID_READ;
        if ((hdr0 & 0xffffu) == 0x23u) {
            if (nvxnu_kpi_pci_cfg_read(h, off + 4, 4, &hdr1) != 0 || nvxnu_kpi_pci_cfg_read(h, off + 8, 4, &hdr2) != 0)
                return NV_ERR_INVALID_READ;
            if ((hdr1 & 0xffffu) == 0x10deu && (hdr2 & 0xffffu) == id) {
                *offset = off;
                *length = hdr1 >> 20;
                return NV_OK;
            }
        }
        off = hdr0 >> 20;
        if (off == 0) {
            nv_printf(NV_DBG_INFO, "NVRM: Failed to find NVIDIA DVSEC%u\n", id);
            return NV_ERR_NOT_SUPPORTED;
        }
    }
    nv_printf(NV_DBG_ERRORS, "NVRM: Malformed PCI extended capability chain: traversal limit reached\n");
    return NV_ERR_CYCLE_DETECTED;
}

/* DVSEC 3 holds the GPU's PDI: 64 bits at +0xc/+0x10, in a capability of at least 0x14 bytes. */
NV_STATUS NV_API_CALL nv_pci_read_gpu_pdi_from_dvsec(nv_state_t *nv, NvU64 *pdi)
{
    NvU32 off, len, lo, hi;
    NvU64 v;
    NV_STATUS st;

    if (nv == NULL || pdi == NULL || nv->handle == NULL)
        return NV_ERR_INVALID_ARGUMENT;
    st = find_nvidia_dvsec(nv->handle, 3, &off, &len);
    if (st != NV_OK)
        return st;
    if (len < 0x14u)
        return NV_ERR_INVALID_DATA;
    if (off > CFG_MAX - 0x14u)
        return NV_ERR_INVALID_OFFSET;
    if (nvxnu_kpi_pci_cfg_read(nv->handle, off + 0xc, 4, &lo) != 0 ||
        nvxnu_kpi_pci_cfg_read(nv->handle, off + 0x10, 4, &hi) != 0)
        return NV_ERR_INVALID_READ;
    v = ((NvU64)hi << 32) | lo;
    if (v == 0 || v == ~(NvU64)0) {
        nv_printf(NV_DBG_ERRORS, "NVRM: Invalid PDI value 0x%llx found in NVIDIA DVSEC3\n", v);
        return NV_ERR_NOT_SUPPORTED;
    }
    *pdi = v;
    return NV_OK;
}

/* CXL caching needs a CXL device DVSEC (vendor 0x1e98, ID 0); desktop GPUs have none, as Linux then reports. */
void NV_API_CALL nv_pci_cxl_set_caching(nv_state_t *nv, NvBool cache_enable)
{
    (void)nv; (void)cache_enable;
    nv_printf(NV_DBG_ERRORS, "NVRM: Invalid CXL DVSEC\n");
}

/* Linux returns NV_ERR_NOT_SUPPORTED on x86: only coherent (AArch64) platforms describe device memory. */
NV_STATUS NV_API_CALL nv_get_device_memory_config(nv_state_t *nv, NvU64 *compr_addr_sys_phys, NvU64 *addr_guest_phys,
                                                  NvU64 *size_guest_phys, NvU64 *rsvd_phys, NvU32 *addr_width,
                                                  NvS32 *node_id)
{
    (void)nv; (void)compr_addr_sys_phys; (void)addr_guest_phys; (void)size_guest_phys; (void)rsvd_phys;
    (void)addr_width; (void)node_id;
    return NV_ERR_NOT_SUPPORTED;
}

/* GPUDirect RDMA needs peer DMA mappings, which this layer does not provide (nv_dma_map_peer is a stub): no PCI
 * topology supports it here. */
NvBool NV_API_CALL nv_grdma_pci_topology_supported(nv_state_t *nv, nv_dma_device_t *dma_peer)
{
    (void)nv; (void)dma_peer;
    return NV_FALSE;
}

/* --- x86 port I/O ----------------------------------------------------------------------------------------------- */

NvU8 NV_API_CALL os_io_read_byte(NvU32 address)
{
    NvU8 v;
    __asm__ __volatile__("inb %w1, %0" : "=a"(v) : "Nd"((NvU16)address));
    return v;
}

NvU16 NV_API_CALL os_io_read_word(NvU32 address)
{
    NvU16 v;
    __asm__ __volatile__("inw %w1, %0" : "=a"(v) : "Nd"((NvU16)address));
    return v;
}

NvU32 NV_API_CALL os_io_read_dword(NvU32 address)
{
    NvU32 v;
    __asm__ __volatile__("inl %w1, %0" : "=a"(v) : "Nd"((NvU16)address));
    return v;
}

void NV_API_CALL os_io_write_byte(NvU32 address, NvU8 value)
{
    __asm__ __volatile__("outb %0, %w1" : : "a"(value), "Nd"((NvU16)address));
}

void NV_API_CALL os_io_write_word(NvU32 address, NvU16 value)
{
    __asm__ __volatile__("outw %0, %w1" : : "a"(value), "Nd"((NvU16)address));
}

void NV_API_CALL os_io_write_dword(NvU32 address, NvU32 value)
{
    __asm__ __volatile__("outl %0, %w1" : : "a"(value), "Nd"((NvU16)address));
}

/* --- platform ----------------------------------------------------------------------------------------------------- */

NvBool NV_API_CALL nv_is_chassis_notebook(void)
{
    return nvxnu_kpi_is_notebook() ? NV_TRUE : NV_FALSE;
}

/* macOS on x86 sleeps through S3 and never configures suspend-to-idle. */
NvBool NV_API_CALL nv_platform_supports_s0ix(void) { return NV_FALSE; }
NvBool NV_API_CALL nv_s2idle_pm_configured(void)   { return NV_FALSE; }

NV_STATUS NV_API_CALL os_get_is_openrm(NvBool *bIsOpenRm)
{
    *bIsOpenRm = NV_TRUE;  /* this is the open RM, as Linux reports on x86_64 */
    return NV_OK;
}

/* The Darwin kernel version, as Linux reports its kernel release. */
NV_STATUS NV_API_CALL os_get_version_info(os_version_info *info)
{
    unsigned int a, b, c;

    nvxnu_kpi_os_version(&a, &b, &c);
    info->os_major_version = a;
    info->os_minor_version = b;
    info->os_build_number = c;
    info->os_build_version_str = nvxnu_kpi_os_version_string();
    info->os_build_date_plus_str = NULL;
    return NV_OK;
}

/* Every x86 macOS boot is a UEFI boot (Apple firmware or OpenCore). */
NvBool NV_API_CALL os_is_efi_enabled(void)
{
    return NV_TRUE;
}

/* The RM maps the SMBIOS entry point by physical address. macOS publishes it in the IORegistry, not as an address a
 * kext can hand over yet; until K1 wires that up, the RM is told SMBIOS is not available. */
NV_STATUS NV_API_CALL os_get_smbios_header(NvU64 *pSmbsAddr)
{
    (void)pSmbsAddr;
    NVXNU_STUB_HIT("os_get_smbios_header");
    return NV_ERR_NOT_SUPPORTED;
}

/* Not a device-VM build, as on Linux without NV_DEVICE_VM_BUILD. */
NV_STATUS NV_API_CALL os_device_vm_present(void)
{
    return NV_ERR_NOT_SUPPORTED;
}

/* SoC interrupts only exist on Tegra; a dGPU has none, so these answer as Linux does with no SoC IRQ in progress. */
NV_STATUS NV_API_CALL nv_get_current_irq_priv_data(nv_state_t *nv, NvU32 *priv_data)
{
    int i;

    if (nv->current_soc_irq == -1) {
        nv_printf(NV_DBG_ERRORS, "nv_get_current_irq_priv_data:No SOC interrupt in progress\n");
        return NV_ERR_GENERIC;
    }
    for (i = 0; i < (int)nv->num_soc_irqs; i++) {
        if (nv->soc_irq_info[i].irq_num != nv->current_soc_irq)
            continue;
        if (nv->soc_irq_info[i].irq_type == NV_SOC_IRQ_GPIO_TYPE)
            *priv_data = nv->soc_irq_info[i].irq_data.gpio_num;
        else if (nv->soc_irq_info[i].irq_type == NV_SOC_IRQ_DPAUX_TYPE)
            *priv_data = nv->soc_irq_info[i].irq_data.dpaux_instance;
    }
    return NV_OK;
}

nv_soc_irq_type_t NV_API_CALL nv_get_current_irq_type(nv_state_t *nv)
{
    int i;

    for (i = 0; i < (int)nv->num_soc_irqs; i++)
        if (nv->soc_irq_info[i].irq_num == nv->current_soc_irq)
            return nv->soc_irq_info[i].irq_type;
    return NV_SOC_IRQ_INVALID_TYPE;
}

/* Linux: save state, pcie_reset_flr, restore state; nothing is returned, a failure is only logged. */
static void bar1_reapply(void *h);

void NV_API_CALL os_pci_trigger_flr(void *handle)
{
    int rc;

    if (handle == NULL || !nvxnu_may_sleep())
        return;
    nv_printf(NV_DBG_INFO, "NVRM: %s() Start to trigger FLR\n", __FUNCTION__);
    rc = nvxnu_kpi_pci_flr(handle);
    bar1_reapply(handle);
    if (rc == -1)
        nv_printf(NV_DBG_ERRORS, "NVRM: %s() PCI FLR not supported\n", __FUNCTION__);
    else if (rc != 0)
        nv_printf(NV_DBG_ERRORS, "NVRM: %s() PCI FLR might have failed\n", __FUNCTION__);
}

/* K1 (D-K31): the Resizable BAR capability (PCIe 7.8.6, extended capability 0x15) entry of one BAR: the offset of
 * its control register, the sizes it offers (bit k = 2^k MiB) and the size in force (log2 MiB). */
static NvBool rebar_entry(void *h, NvU32 bar, NvU32 *ctrl_off, NvU32 *sizes, NvU32 *current_log2_mb)
{
    NvU32 off = EXT_CAP_START, hdr, ctrl, cap, n, e, i;

    for (i = 0; i < EXT_CAP_MAX_ITER; i++) {
        if (off < EXT_CAP_START || off >= CFG_MAX || (off & 3u) != 0)
            return NV_FALSE;
        if (nvxnu_kpi_pci_cfg_read(h, off, 4, &hdr) != 0 || hdr == 0xffffffffu)
            return NV_FALSE;
        if ((hdr & 0xffffu) == 0x15u)
            break;
        off = hdr >> 20;
        if (off == 0)
            return NV_FALSE;
    }
    if (i == EXT_CAP_MAX_ITER || nvxnu_kpi_pci_cfg_read(h, off + 8, 4, &ctrl) != 0)
        return NV_FALSE;
    n = (ctrl >> 5) & 7u;  /* number of resizable BARs, in the first control register */
    for (e = 0; e < n && e < 6; e++) {
        if (nvxnu_kpi_pci_cfg_read(h, off + 8 + 8 * e, 4, &ctrl) != 0 ||
            nvxnu_kpi_pci_cfg_read(h, off + 4 + 8 * e, 4, &cap) != 0)
            return NV_FALSE;
        if ((ctrl & 7u) == bar) {
            *ctrl_off = off + 8 + 8 * e;
            *sizes = (cap >> 4) & 0x0fffffffu;
            *current_log2_mb = (ctrl >> 8) & 0x3fu;
            return NV_TRUE;
        }
    }
    return NV_FALSE;
}

/* In the fifth K1 boot BAR1 was 64 MiB and every read through it returned 0xbad0ac00, while the reference driver,
 * which runs this card, always resizes BAR1 to 8 GiB first. Read only. */
NvBool nvxnu_pci_rebar(void *h, NvU32 bar, NvU32 *sizes, NvU32 *current_log2_mb)
{
    NvU32 ctrl_off;

    return rebar_entry(h, bar, &ctrl_off, sizes, current_log2_mb);
}

/* --- K1 (D-K32): BAR1 resized and placed before the RM starts ----------------------------------------------------
 * The firmware leaves this card's BAR1 at 64 MiB, under the boot screen, and macOS keeps it there. Linux would resize
 * it (nv_resize_pcie_bars, pci_resize_resource) and let the PCI core place it; on macOS nobody does, so the layer does
 * both itself, with the boot-arg xnvgbar1=<base> naming the place: a free, size-aligned range of the host bridge's
 * 64-bit window. Written from the PCIe base specification (7.5.1.2 BARs, 7.5.1.3 bridge windows, 7.8.6 Resizable
 * BAR): with memory decoding off, the BAR1 size goes to the largest offered up to 8 GiB, BAR1 to base, every other
 * prefetchable BAR of the GPU right after it, and the upstream bridge's prefetchable window around them. Refused,
 * with nothing written, when a range is not free (any other PCI device's memory in the new window, or in the bridge's
 * old prefetchable window), when the CPU cannot address it or when the configuration is not what this expects. */

static struct {
    void  *dev;
    NvU64  old_phys, old_size, new_phys;
    NvU32  ctrl_off, ctrl;
    NvU32  regs[6], regs_hi[6];  /* BAR register values after the placement */
    NvBool moved[6];
    /* D-K42: what the firmware left, for nvxnu_pci_bar1_undo at shutdown */
    void  *bridge;
    NvU32  fw_ctrl, fw_lo[6], fw_hi[6], fw_b24, fw_b28, fw_b2c;
    NvBool undone;
    NvU64  win_end;  /* the bridge window's last byte after the placement */
} bar1_placed;

static NvU32 cfg32(void *h, NvU32 off)
{
    NvU32 v = 0xffffffffu;

    (void)nvxnu_kpi_pci_cfg_read(h, off, 4, &v);
    return v;
}

static void put32(void *h, NvU32 off, NvU32 v)
{
    (void)nvxnu_kpi_pci_cfg_write(h, off, 4, v);
}

static void bar_write64(void *h, NvU32 bar, NvU64 addr)
{
    put32(h, 0x10u + 4u * bar, (NvU32)addr);
    put32(h, 0x14u + 4u * bar, (NvU32)(addr >> 32));
}

static NvU64 bar_read64(void *h, NvU32 bar)
{
    return ((NvU64)cfg32(h, 0x14u + 4u * bar) << 32) | (cfg32(h, 0x10u + 4u * bar) & ~0xfu);
}

/* What nvxnu_bar1_target decides for this card: the size, 0 to leave BAR1 alone */
static NvU64 bar1_target(const struct nvxnu_pci_info *pi, NvU32 sizes)
{
    unsigned long long con = 0;
    unsigned int cw, ch, cd, cp;
    int inside = nvxnu_kpi_boot_console(&con, &cw, &ch, &cd, &cp) != 0;

    con &= ~3ull;  /* flag bits of the console's address */
    inside = inside && con >= pi->bar[1].phys && con - pi->bar[1].phys < pi->bar[1].size;
    return nvxnu_bar1_target(pi->bar[1].size, sizes, inside);
}

int nvxnu_pci_place_bar1(void *dev, void *bridge, struct nvxnu_pci_info *pi, NvU64 base, NvU32 cpu_phys_bits)
{
    NvU32 ctrl_off, sizes, cur, t, cmd, bcmd, w, i;
    NvU64 size, next, end, old_base, old_limit, plan[6] = { 0 };
    NvBool move[6] = { NV_FALSE };

    if (dev == NULL || pi == NULL || base == 0)
        return 0;
    if (bridge == NULL || (cfg32(bridge, 0x0c) >> 16 & 0x7fu) != 1u) {
        nv_printf(NV_DBG_ERRORS, "NVRM: BAR1 placement: no PCI-to-PCI bridge above the GPU; BAR1 left alone\n");
        return -1;
    }
    if (!(pi->bar[1].flags & NVXNU_BAR_64) || !(pi->bar[1].flags & NVXNU_BAR_PREFETCH) ||
        !rebar_entry(dev, 1, &ctrl_off, &sizes, &cur)) {
        nv_printf(NV_DBG_ERRORS, "NVRM: BAR1 placement: BAR1 is not a resizable 64-bit prefetchable BAR; left alone\n");
        return -1;
    }
    size = bar1_target(pi, sizes);
    if (size == 0) {
        nv_printf(NV_DBG_ERRORS, "NVRM: BAR1 placement: BAR1 is %llu MiB and needs no change (mask 0x%x); left alone\n",
                  pi->bar[1].size >> 20, sizes);
        return 0;
    }
    for (t = 0; ((NvU64)1 << (20 + t)) < size; t++)
        ;
    /* the plan: BAR1 at base, then each other prefetchable memory BAR, each aligned to its own size */
    if ((base & (size - 1)) != 0 || base < ((NvU64)1 << 32)) {
        nv_printf(NV_DBG_ERRORS, "NVRM: BAR1 placement: base 0x%llx is not a %llu MiB-aligned address above 4 GiB\n",
                  base, size >> 20);
        return -1;
    }
    plan[1] = base;
    move[1] = NV_TRUE;
    next = base + size;
    for (i = 0; i < 6; i++) {
        const struct nvxnu_pci_bar *b = &pi->bar[i];

        if (i == 1 || b->size == 0 || (b->flags & NVXNU_BAR_IO) || !(b->flags & NVXNU_BAR_PREFETCH))
            continue;
        if (!(b->flags & NVXNU_BAR_64) || (b->size & (b->size - 1)) != 0) {
            nv_printf(NV_DBG_ERRORS, "NVRM: BAR1 placement: prefetchable BAR%u is not 64-bit; left alone\n", i);
            return -1;
        }
        next = (next + b->size - 1) & ~(b->size - 1);
        plan[i] = next;
        move[i] = NV_TRUE;
        next += b->size;
    }
    end = next - 1;
    if (cpu_phys_bits != 0 && cpu_phys_bits < 64 && end >= ((NvU64)1 << cpu_phys_bits)) {
        nv_printf(NV_DBG_ERRORS, "NVRM: BAR1 placement: 0x%llx-0x%llx is past the CPU's %u address bits\n", base, end,
                  cpu_phys_bits);
        return -1;
    }
    /* the bridge's prefetchable window must be 64-bit and hold nothing but this GPU */
    w = cfg32(bridge, 0x24);
    if ((w & 0xfu) != 1u) {
        nv_printf(NV_DBG_ERRORS, "NVRM: BAR1 placement: the bridge's prefetchable window is not 64-bit (0x%x)\n", w);
        return -1;
    }
    old_base = ((NvU64)cfg32(bridge, 0x28) << 32) | ((NvU64)(w & 0xfff0u) << 16);
    old_limit = ((NvU64)cfg32(bridge, 0x2c) << 32) | ((NvU64)(w & 0xfff00000u)) | 0xfffffu;
    if (old_limit >= old_base && nvxnu_kpi_pci_mem_in_use(dev, old_base, old_limit - old_base + 1) != 0) {
        nv_printf(NV_DBG_ERRORS, "NVRM: BAR1 placement: another device uses the bridge window 0x%llx-0x%llx\n",
                  old_base, old_limit);
        return -1;
    }
    if (nvxnu_kpi_pci_mem_in_use(dev, base, end - base + 1) != 0) {
        nv_printf(NV_DBG_ERRORS, "NVRM: BAR1 placement: 0x%llx-0x%llx is in use\n", base, end);
        return -1;
    }

    nv_printf(NV_DBG_ERRORS, "NVRM: BAR1 placement: %llu MiB at 0x%llx -> %llu MiB at 0x%llx; bridge window "
              "0x%llx-0x%llx -> 0x%llx-0x%llx\n", pi->bar[1].size >> 20, pi->bar[1].phys, size >> 20, base,
              old_base, old_limit, base, end);
    cmd = cfg32(dev, 0x04) & 0xffffu;
    bcmd = cfg32(bridge, 0x04) & 0xffffu;
    bar1_placed.fw_ctrl = cfg32(dev, ctrl_off);
    for (i = 0; i < 6; i++) {
        bar1_placed.fw_lo[i] = cfg32(dev, 0x10u + 4u * i);
        bar1_placed.fw_hi[i] = i < 5 ? cfg32(dev, 0x14u + 4u * i) : 0;
    }
    bar1_placed.fw_b24 = cfg32(bridge, 0x24);
    bar1_placed.fw_b28 = cfg32(bridge, 0x28);
    bar1_placed.fw_b2c = cfg32(bridge, 0x2c);
    /* what the firmware and macOS left, before anything is written (a boot with Resizable BAR on Auto failed) */
    nv_printf(NV_DBG_ERRORS, "NVRM: BAR1 before: ReBAR 0x%x, BAR0 0x%x, BAR1 0x%x:%x, BAR3 0x%x:%x, command 0x%x, "
              "bridge command 0x%x, window 0x%x %x:%x\n", bar1_placed.fw_ctrl, bar1_placed.fw_lo[0], bar1_placed.fw_lo[2],
              bar1_placed.fw_lo[1], bar1_placed.fw_lo[4], bar1_placed.fw_lo[3], cmd, bcmd, bar1_placed.fw_b24,
              bar1_placed.fw_b2c, bar1_placed.fw_b28);
    (void)nvxnu_kpi_pci_cfg_write(dev, 0x04, 2, cmd & ~0x6u);  /* memory decoding and bus mastering off */
    put32(dev, ctrl_off, (cfg32(dev, ctrl_off) & ~0x3f00u) | (t << 8));
    for (i = 0; i < 6; i++)
        if (move[i])
            bar_write64(dev, i, plan[i]);
    put32(bridge, 0x28, (NvU32)(base >> 32));
    put32(bridge, 0x2c, (NvU32)(end >> 32));
    put32(bridge, 0x24, (NvU32)((base >> 16) & 0xfff0u) | ((NvU32)end & 0xfff00000u));
    (void)nvxnu_kpi_pci_cfg_write(bridge, 0x04, 2, bcmd | 0x2u);
    (void)nvxnu_kpi_pci_cfg_write(dev, 0x04, 2, cmd | 0x2u);  /* memory decoding back on; mastering as it was */

    if (((cfg32(dev, ctrl_off) >> 8) & 0x3fu) != t || bar_read64(dev, 1) != base) {
        nv_printf(NV_DBG_ERRORS, "NVRM: BAR1 placement did not take (ReBAR 0x%x, BAR1 0x%llx); old values back\n",
                  cfg32(dev, ctrl_off), bar_read64(dev, 1));
        (void)nvxnu_kpi_pci_cfg_write(dev, 0x04, 2, cmd & ~0x6u);
        put32(dev, ctrl_off, (cfg32(dev, ctrl_off) & ~0x3f00u) | (cur << 8));
        for (i = 0; i < 6; i++)
            if (move[i])
                bar_write64(dev, i, pi->bar[i].phys);
        put32(bridge, 0x28, (NvU32)(old_base >> 32));
        put32(bridge, 0x2c, (NvU32)(old_limit >> 32));
        put32(bridge, 0x24, (NvU32)((old_base >> 16) & 0xfff0u) | ((NvU32)old_limit & 0xfff00000u));
        (void)nvxnu_kpi_pci_cfg_write(dev, 0x04, 2, cmd);
        return -2;
    }
    (void)nvxnu_kpi_pci_cfg_write(dev, 0x04, 2, cmd);
    bar1_placed.dev = dev;
    bar1_placed.bridge = bridge;
    bar1_placed.undone = NV_FALSE;
    bar1_placed.ctrl_off = ctrl_off;
    bar1_placed.ctrl = cfg32(dev, ctrl_off);
    bar1_placed.old_phys = pi->bar[1].phys;
    for (i = 0; i < 6; i++) {
        bar1_placed.moved[i] = move[i];
        if (move[i]) {
            bar1_placed.regs[i] = cfg32(dev, 0x10u + 4u * i);
            bar1_placed.regs_hi[i] = cfg32(dev, 0x14u + 4u * i);
            pi->bar[i].phys = plan[i];
        }
    }
    bar1_placed.old_size = pi->bar[1].size;
    bar1_placed.new_phys = base;
    bar1_placed.win_end = end;
    pi->bar[1].phys = base;
    pi->bar[1].size = size;
    /* D-K35: the device's IODeviceMemory list is what IOKit readers (framebuffers, nvxnu_kpi_pci_info itself) take as
     * its BARs; the sixth K1 boot showed it still at the old 64 MiB BAR1 after the move. */
    for (i = 0; i < 6; i++)
        if (move[i] && nvxnu_kpi_pci_bar_range_set(dev, 0x10u + 4u * i, pi->bar[i].phys, pi->bar[i].size) < 0)
            nv_printf(NV_DBG_ERRORS, "NVRM: BAR%u moved, but its IODeviceMemory entry could not be updated\n", i);
    nv_printf(NV_DBG_ERRORS, "NVRM: BAR1 placed: %llu MiB at 0x%llx\n", size >> 20, base);
    return 1;
}

/* No xnvgbar1=<base>: the place is the highest free, size-aligned slot of the host bridge's largest 64-bit window
 * (nvxnu_bar1_auto.h). BAR1 is sized as nvxnu_pci_place_bar1 will size it, followed by the other prefetchable BARs.
 * Nothing written when no window or no free slot is found. */
static int bar1_busy(void *ctx, uint64_t base, uint64_t len)
{
    return nvxnu_kpi_pci_mem_in_use(ctx, base, len);
}

unsigned long long nvxnu_pci_bar1_auto_base(void *dev, const struct nvxnu_pci_info *pi, const unsigned char *crs,
                                            unsigned int len, unsigned int cpu_phys_bits)
{
    struct nvxnu_win ws[16], w;
    NvU32 ctrl_off, sizes, cur, i, n;
    NvU64 size, next;
    uint64_t base = 0;

    if (dev == NULL || pi == NULL || !rebar_entry(dev, 1, &ctrl_off, &sizes, &cur))
        return 0;
    size = bar1_target(pi, sizes);
    if (size == 0)
        return 0;  /* where the firmware put it is where it stays */
    for (next = size, i = 0; i < 6; i++) {
        const struct nvxnu_pci_bar *b = &pi->bar[i];

        if (i == 1 || b->size == 0 || (b->flags & NVXNU_BAR_IO) || !(b->flags & NVXNU_BAR_PREFETCH))
            continue;
        next = ((next + b->size - 1) & ~(b->size - 1)) + b->size;
    }
    n = nvxnu_crs_mem_windows(crs, len, ws, 16);
    if (!nvxnu_bar1_pick_window(ws, n, cpu_phys_bits, &w)) {
        nv_printf(NV_DBG_ERRORS, "NVRM: BAR1 placement: no 64-bit window in the host bridge's _CRS (%u windows); "
                  "BAR1 left alone (xnvgbar1=<base> names one)\n", n);
        return 0;
    }
    if (!nvxnu_bar1_pick_slot(&w, size, next, bar1_busy, dev, &base)) {
        nv_printf(NV_DBG_ERRORS, "NVRM: BAR1 placement: no free %llu MiB slot in 0x%llx-0x%llx; BAR1 left alone\n",
                  next >> 20, w.min, w.max);
        return 0;
    }
    nv_printf(NV_DBG_ERRORS, "NVRM: BAR1 placement: host bridge window 0x%llx-0x%llx, slot 0x%llx (auto)\n", w.min,
              w.max, base);
    return base;
}

/* After a function level reset the BAR sizes may be back at their defaults, and the restored configuration holds the
 * placed addresses: the BAR1 size goes back first, then the addresses (D-K32). */
static void bar1_reapply(void *h)
{
    NvU32 cmd, i;

    if (bar1_placed.dev == NULL || bar1_placed.dev != h)
        return;
    cmd = cfg32(h, 0x04) & 0xffffu;
    (void)nvxnu_kpi_pci_cfg_write(h, 0x04, 2, cmd & ~0x6u);
    put32(h, bar1_placed.ctrl_off, bar1_placed.ctrl);
    for (i = 0; i < 6; i++)
        if (bar1_placed.moved[i]) {
            put32(h, 0x10u + 4u * i, bar1_placed.regs[i]);
            put32(h, 0x14u + 4u * i, bar1_placed.regs_hi[i]);
        }
    (void)nvxnu_kpi_pci_cfg_write(h, 0x04, 2, cmd);
}

/* After system sleep: IOPCIFamily put back the config space it shadowed, but not the Resizable BAR size (extended
 * space) and maybe not the bridge window this layer made. Whatever differs from the placement is written again
 * (size first, then the BARs, then the window, as at placement). 1 something was put back, 0 nothing differed or
 * nothing was placed. */
int nvxnu_pci_bar1_after_wake(void *h)
{
    NvU32 i, w;
    NvU64 end;
    NvBool differ = NV_FALSE;
    void *br;

    if (h == NULL || bar1_placed.dev == NULL || bar1_placed.dev != h || bar1_placed.undone)
        return 0;
    if (((cfg32(h, bar1_placed.ctrl_off) ^ bar1_placed.ctrl) & 0x3f00u) != 0)
        differ = NV_TRUE;
    for (i = 0; i < 6; i++)
        if (bar1_placed.moved[i] && (cfg32(h, 0x10u + 4u * i) != bar1_placed.regs[i] ||
                                     cfg32(h, 0x14u + 4u * i) != bar1_placed.regs_hi[i]))
            differ = NV_TRUE;
    if (differ)
        bar1_reapply(h);
    br = bar1_placed.bridge;
    if (br != NULL) {
        end = bar1_placed.win_end;
        w = (NvU32)((bar1_placed.new_phys >> 16) & 0xfff0u) | ((NvU32)end & 0xfff00000u);
        if ((cfg32(br, 0x24) & 0xfff0fff0u) != (w & 0xfff0fff0u) || cfg32(br, 0x28) != (NvU32)(bar1_placed.new_phys >> 32) ||
            cfg32(br, 0x2c) != (NvU32)(end >> 32)) {
            put32(br, 0x24, 0x0000fff0u);
            put32(br, 0x28, (NvU32)(bar1_placed.new_phys >> 32));
            put32(br, 0x2c, (NvU32)(end >> 32));
            put32(br, 0x24, w);
            differ = NV_TRUE;
        }
    }
    if (differ)
        nv_printf(NV_DBG_ERRORS, "NVRM: wake: the BAR1 placement was put back\n");
    return differ ? 1 : 0;
}

/* D-K42, as the reference driver's NVRM at systemWillShutdown (nvrm_shutdown_plan.h) and NVIDIA's nv_pci_shutdown (bus mastering
 * cleared): before power-off or restart the firmware gets back the layout it made, so it never starts from a BAR1 it did
 * not place with the card still mastering the bus. Order of the placement's own rollback: decoding and mastering off,
 * the Resizable BAR size, the card's BARs, the bridge window closed (base above limit) then reopened at its old range,
 * and the command word as it was, with mastering off. 1 put back, 0 nothing was moved (mastering off only). */
int nvxnu_pci_bar1_undo(void *h)
{
    NvU32 cmd, i;
    void *br;

    if (h == NULL)
        return 0;
    cmd = cfg32(h, 0x04) & 0xffffu;
    if (bar1_placed.dev == NULL || bar1_placed.dev != h || bar1_placed.undone) {
        (void)nvxnu_kpi_pci_cfg_write(h, 0x04, 2, cmd & ~0x4u);
        return 0;
    }
    br = bar1_placed.bridge;
    (void)nvxnu_kpi_pci_cfg_write(h, 0x04, 2, cmd & ~0x6u);
    put32(h, bar1_placed.ctrl_off, bar1_placed.fw_ctrl);
    for (i = 0; i < 6; i++)
        if (bar1_placed.moved[i]) {
            put32(h, 0x10u + 4u * i, bar1_placed.fw_lo[i]);
            put32(h, 0x14u + 4u * i, bar1_placed.fw_hi[i]);
        }
    if (br != NULL) {
        put32(br, 0x24, 0x0000fff0u);
        put32(br, 0x28, bar1_placed.fw_b28);
        put32(br, 0x2c, bar1_placed.fw_b2c);
        put32(br, 0x24, bar1_placed.fw_b24);
    }
    (void)nvxnu_kpi_pci_cfg_write(h, 0x04, 2, cmd & ~0x4u);
    bar1_placed.undone = NV_TRUE;
    return 1;
}

/* D-K34: after the move, tell the platform its console's new physical address, as IOPCIFamily does when it relocates
 * the console's device (IOPlatformExpert::setConsoleInfo, kPEBaseAddressChange): the kernel's video console then
 * writes through the new BAR1 into the same video memory, and every later reader of the console information
 * (the RM through nv_get_screen_info, the framebuffers) gets an address the card decodes. 1 moved, 0 nothing to do
 * (no move, no console, console elsewhere), -1 the platform refused. */
int nvxnu_pci_bar1_console_follow(void *h)
{
    if (bar1_placed.dev == NULL || bar1_placed.dev != h)
        return 0;
    return nvxnu_kpi_console_rebase(bar1_placed.old_phys, bar1_placed.old_size, bar1_placed.new_phys);
}

/* D-K32: the firmware console sat in BAR1 before the move; its video memory did not move with the window, so the
 * same offset in the new BAR1 shows it. Returns the address to report for a console found at phys. */
NvU64 nvxnu_pci_bar1_translate(void *h, NvU64 phys)
{
    if (bar1_placed.dev == NULL || bar1_placed.dev != h || phys < bar1_placed.old_phys ||
        phys - bar1_placed.old_phys >= bar1_placed.old_size)
        return phys;
    return bar1_placed.new_phys + (phys - bar1_placed.old_phys);
}
