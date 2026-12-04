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
void NV_API_CALL os_pci_trigger_flr(void *handle)
{
    int rc;

    if (handle == NULL || !nvxnu_may_sleep())
        return;
    nv_printf(NV_DBG_INFO, "NVRM: %s() Start to trigger FLR\n", __FUNCTION__);
    rc = nvxnu_kpi_pci_flr(handle);
    if (rc == -1)
        nv_printf(NV_DBG_ERRORS, "NVRM: %s() PCI FLR not supported\n", __FUNCTION__);
    else if (rc != 0)
        nv_printf(NV_DBG_ERRORS, "NVRM: %s() PCI FLR might have failed\n", __FUNCTION__);
}

/* K1 (D-K31): what the Resizable BAR capability (PCIe 7.8.6, extended capability 0x15) says about one BAR. In the
 * fifth K1 boot BAR1 was 64 MiB and every read through it returned 0xbad0ac00 while the NullMoth driver, which runs
 * this card, always resizes BAR1 to 8 GiB first. Nothing is written here: the record says which sizes the card offers
 * and which one is in force, so the next boot shows whether the BAR1 size is what differs. sizes bit k = 2^k MiB. */
NvBool nvxnu_pci_rebar(void *h, NvU32 bar, NvU32 *sizes, NvU32 *current_log2_mb)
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
            *sizes = (cap >> 4) & 0x0fffffffu;
            *current_log2_mb = (ctrl >> 8) & 0x3fu;
            return NV_TRUE;
        }
    }
    return NV_FALSE;
}
