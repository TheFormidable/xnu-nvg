/*
 * XNU layer for NVIDIA's RM (K0e): ACPI, runtime power, I2C, the boot console and SoC display IDs.
 * Linux: kernel-open/nvidia/nv-acpi.c, nv-i2c.c, nv.c, os-interface.c (behaviour observed, not copied).
 *
 * ACPI, runtime power management and I2C answer as Linux built without them (no NV_LINUX_ACPI_EVENTS_SUPPORTED, no
 * NV_PM_RUNTIME_AVAILABLE, no CONFIG_I2C): the RM has a path for each of those kernels. The real macOS paths
 * (IOACPIPlatformDevice::evaluateObject on the GPU's ACPI node, IOKit power management, IOI2C) are K1 work; until
 * then every one of these logs its first call, so a K1 run shows which the RM asks for on this machine.
 */
#include "os-interface.h"
#include "nv.h"
#include "nvxnu_internal.h"
#include "nvxnu_state.h"

/* --- ACPI ---------------------------------------------------------------------------------------------------- */

void NV_API_CALL nv_acpi_methods_init(NvU32 *handlesPresent)
{
    NVXNU_STUB_HIT("nv_acpi_methods_init");
    *handlesPresent = 0;
}

void NV_API_CALL nv_acpi_methods_uninit(void) { }

NV_STATUS NV_API_CALL nv_acpi_dsm_method(nv_state_t *nv, NvU8 *pAcpiDsmGuid, NvU32 acpiDsmRev,
                                         NvBool acpiNvpcfDsmFunction, NvU32 acpiDsmSubFunction, void *pInParams,
                                         NvU16 inParamSize, NvU32 *outStatus, void *pOutData, NvU16 *pSize)
{
    (void)nv; (void)pAcpiDsmGuid; (void)acpiDsmRev; (void)acpiNvpcfDsmFunction; (void)acpiDsmSubFunction;
    (void)pInParams; (void)inParamSize; (void)outStatus; (void)pOutData; (void)pSize;
    NVXNU_STUB_HIT("nv_acpi_dsm_method");
    return NV_ERR_NOT_SUPPORTED;
}

NV_STATUS NV_API_CALL nv_acpi_d3cold_dsm_for_upstream_port(nv_state_t *nv, NvU8 *pAcpiDsmGuid, NvU32 acpiDsmRev,
                                                           NvU32 acpiDsmSubFunction, NvU32 *data)
{
    (void)nv; (void)pAcpiDsmGuid; (void)acpiDsmRev; (void)acpiDsmSubFunction; (void)data;
    NVXNU_STUB_HIT("nv_acpi_d3cold_dsm_for_upstream_port");
    return NV_ERR_NOT_SUPPORTED;
}

NV_STATUS NV_API_CALL nv_acpi_ddc_method(nv_state_t *nv, void *pEdidBuffer, NvU32 *pSize, NvBool bReadMultiBlock)
{
    (void)nv; (void)pEdidBuffer; (void)pSize; (void)bReadMultiBlock;
    NVXNU_STUB_HIT("nv_acpi_ddc_method");
    return NV_ERR_NOT_SUPPORTED;
}

NV_STATUS NV_API_CALL nv_acpi_rom_method(nv_state_t *nv, NvU32 *pInData, NvU32 *pOutData)
{
    (void)nv; (void)pInData; (void)pOutData;
    NVXNU_STUB_HIT("nv_acpi_rom_method");
    return NV_ERR_NOT_SUPPORTED;
}

NV_STATUS NV_API_CALL nv_acpi_dod_method(nv_state_t *nv, NvU32 *pOutData, NvU32 *pSize)
{
    (void)nv; (void)pOutData; (void)pSize;
    NVXNU_STUB_HIT("nv_acpi_dod_method");
    return NV_ERR_NOT_SUPPORTED;
}

NV_STATUS NV_API_CALL nv_acpi_get_powersource(NvU32 *ac_plugged)
{
    (void)ac_plugged;
    NVXNU_STUB_HIT("nv_acpi_get_powersource");
    return NV_ERR_NOT_SUPPORTED;
}

NV_STATUS NV_API_CALL nv_acpi_mux_method(nv_state_t *nv, NvU32 *pInOut, NvU32 muxAcpiId, const char *pMethodName)
{
    (void)nv; (void)pInOut; (void)muxAcpiId; (void)pMethodName;
    NVXNU_STUB_HIT("nv_acpi_mux_method");
    return NV_ERR_NOT_SUPPORTED;
}

NvBool NV_API_CALL nv_acpi_is_battery_present(void)
{
    NVXNU_STUB_HIT("nv_acpi_is_battery_present");
    return NV_FALSE;
}

/* Linux reads the RSDP address from the EFI system table. A kext has no KPI for the EFI system table, so the answer is
 * Linux's without CONFIG_EFI; the RM then finds ACPI tables its own way or goes without. */
NV_STATUS NV_API_CALL os_get_acpi_rsdp_from_uefi(NvU32 *pRsdpAddr)
{
    if (pRsdpAddr == NULL)
        return NV_ERR_INVALID_STATE;
    *pRsdpAddr = 0;
    NVXNU_STUB_HIT("os_get_acpi_rsdp_from_uefi");
    return NV_ERR_NOT_SUPPORTED;
}

/* --- runtime power management: Linux without NV_PM_RUNTIME_AVAILABLE ------------------------------------------ */

NV_STATUS NV_API_CALL nv_indicate_idle(nv_state_t *nv)     { (void)nv; return NV_ERR_NOT_SUPPORTED; }
NV_STATUS NV_API_CALL nv_indicate_not_idle(nv_state_t *nv) { (void)nv; return NV_ERR_NOT_SUPPORTED; }
void      NV_API_CALL nv_idle_holdoff(nv_state_t *nv)      { (void)nv; }
NvBool    NV_API_CALL nv_dynamic_power_available(nv_state_t *nv) { (void)nv; return NV_FALSE; }

/* Display audio (kernel/audio/docs/AUDIO-00-diseno.md §4). The RM calls this when it is about to touch the card's HD audio
 * function (ELD, audio state on a hotplug). Linux wakes the companion device through runtime PM. Here the function is
 * found next to the GPU (same domain, bus and slot, function 1), accepted only when it is an NVIDIA HD audio controller
 * (vendor 0x10de, class 0x0403), and if its PMCSR says D3hot it is put back in D0 with the 10 ms the PCI PM
 * specification asks for. It is never put to sleep from here: the OS's own HDA driver owns that. PME_Status (write 1 to
 * clear) is written back as 0 so a pending wake event is not discarded. Thread context only, as the PCI KPI needs. */
void NV_API_CALL nv_audio_dynamic_power(nv_state_t *nv)
{
    unsigned short ven = 0, dev = 0;
    unsigned int v = 0, ptr, id, next, guard, pmcsr, off = 0;
    void *h;

    if (nv == NULL || nv->pci_info.function != 0 || !nvxnu_may_sleep())
        return;
    h = nvxnu_kpi_pci_find(nv->pci_info.domain, nv->pci_info.bus, nv->pci_info.slot, 1, &ven, &dev);
    if (h == NULL)
        return;
    if (ven != 0x10de || nvxnu_kpi_pci_cfg_read(h, 8, 4, &v) != 0 || (v >> 8) != 0x040300u)
        return;
    if (nvxnu_kpi_pci_cfg_read(h, 6, 2, &v) != 0 || !(v & 0x10u) || nvxnu_kpi_pci_cfg_read(h, 0x34, 1, &ptr) != 0)
        return;
    for (ptr &= ~3u, guard = 0; ptr >= 0x40 && ptr < 0x100 && guard < 48; guard++) {   /* capability list */
        if (nvxnu_kpi_pci_cfg_read(h, ptr, 1, &id) != 0 || nvxnu_kpi_pci_cfg_read(h, ptr + 1, 1, &next) != 0)
            return;
        if (id == 0x01u) {                                   /* power management: PMCSR at +4 */
            off = ptr + 4;
            break;
        }
        ptr = next & ~3u;
    }
    if (off == 0 || nvxnu_kpi_pci_cfg_read(h, off, 2, &pmcsr) != 0 || (pmcsr & 3u) == 0)
        return;                                              /* no PM capability, or already D0 */
    if (nvxnu_kpi_pci_cfg_write(h, off, 2, pmcsr & ~0x8003u) != 0)
        return;
    nvxnu_kpi_sleep_ms(10);
    nvxnu_kpi_crumb("audio-wake", (long long)(pmcsr & 3u));
}

/* Linux registers PM notifiers to save video memory before suspend. This layer registers no IOKit sleep/wake
 * interest yet, so it must not claim to: the RM then uses its path for kernels without suspend notifiers. */
NvBool NV_API_CALL os_supports_kernel_suspend_notifiers(void)
{
    return NV_FALSE;
}

/* --- I2C: Linux without CONFIG_I2C ---------------------------------------------------------------------------- */

void *NV_API_CALL nv_i2c_add_adapter(nv_state_t *nv, NvU32 port) { (void)nv; (void)port; return NULL; }
void  NV_API_CALL nv_i2c_del_adapter(nv_state_t *nv, void *data) { (void)nv; (void)data; }
void  NV_API_CALL nv_i2c_unregister_clients(nv_state_t *nv)      { (void)nv; }

/* Only Tegra display devices route I2C through the OS; for a dGPU Linux answers this way even with I2C. */
NV_STATUS NV_API_CALL nv_i2c_transfer(nv_state_t *nv, NvU32 linuxI2CSwPort, NvU8 address, nv_i2c_msg_t *nv_msgs,
                                      int num_msgs)
{
    (void)nv; (void)linuxI2CSwPort; (void)address; (void)nv_msgs; (void)num_msgs;
    return NV_OK;
}

NV_STATUS NV_API_CALL nv_i2c_bus_status(nv_state_t *nv, NvU32 linuxI2CSwPort, NvS32 *scl, NvS32 *sda)
{
    (void)nv; (void)linuxI2CSwPort; (void)scl; (void)sda;
    return NV_ERR_GENERIC;
}

/* --- display --------------------------------------------------------------------------------------------------- */

/* The boot console. On a Mac with this GPU as the boot display, firmware (EFI GOP, or OpenCore) left a linear
 * framebuffer in BAR1; the RM must know it to keep the console alive. Reported only when it lies where
 * NV_IS_CONSOLE_MAPPED expects it on this GPU, as Linux does with screen_info.
 * K1 (D-K30): the RM keeps the firmware console visible through BAR1 only when this answer is exactly BAR1's base
 * (osinit.c, bPreserveBar1ConsoleEnabled). The fourth K1 boot went black with no record of it, so the answer is logged
 * once per GPU, at error level so it reaches the system log. */
static void console_report(nv_state_t *nv, NvU64 phys, NvU32 w, NvU32 h, NvU32 pitch, const char *what)
{
    static NvU64 reported;  /* one bit per GPU minor, enough for the GPUs a Mac holds */
    const nvxnu_gpu_t *g = nv->os_state;  /* set by the probe; absent in tests that pass a bare nv_state_t */
    NvU32 bit = (g != NULL) ? (g->minor & 63u) : 63u;

    if (reported & (1ull << bit))
        return;
    reported |= 1ull << bit;
    nv_printf(NV_DBG_ERRORS, "NVRM: console: phys 0x%llx %ux%u pitch %u; BAR1 0x%llx BAR2 0x%llx: %s\n",
              phys, w, h, pitch, nv->bars[NV_GPU_BAR_INDEX_FB].cpu_address,
              nv->bars[NV_GPU_BAR_INDEX_IMEM].cpu_address, what);
    nvxnu_kpi_crumb("console", (long long)phys);
}

void NV_API_CALL nv_get_screen_info(nv_state_t *nv, NvU64 *pPhysicalAddress, NvU32 *pFbWidth, NvU32 *pFbHeight,
                                    NvU32 *pFbDepth, NvU32 *pFbPitch, NvU64 *pFbSize)
{
    unsigned long long phys;
    unsigned int w, h, d, pitch;

    *pPhysicalAddress = 0;
    *pFbWidth = *pFbHeight = *pFbDepth = *pFbPitch = 0;
    *pFbSize = 0;
    if (!nvxnu_kpi_boot_console(&phys, &w, &h, &d, &pitch)) {
        console_report(nv, 0, 0, 0, 0, "no console from the platform");
        return;
    }
    /* Bisection switch after the seventh and eighth K1 boots (D-K37): xnvgrmcons=0 hides the console from the RM, as
     * the sixth boot effectively did (it never matched BAR1 there), so the RM keeps no BAR1 console mapping. */
    if (nvxnu_kpi_boot_int("xnvgrmcons", 1) == 0) {
        console_report(nv, phys, w, h, pitch, "hidden from the RM (xnvgrmcons=0)");
        return;
    }
    /* D-K34: on x86 the platform's v_baseAddr carries flags in its low two bits (bit 0: "this is a physical address",
     * video_console.c initialize_screen masks them with ~3). The sixth K1 boot got 0x840000001, so the RM never saw
     * its BAR1 base and reserved no console surface. */
    phys &= ~3ull;
    phys = nvxnu_pci_bar1_translate(nv->handle, phys);  /* D-K32: BAR1 moved under the console's video memory */
    if (!NV_HAS_CONSOLE_IN_SYSMEM_CARVEOUT(nv) && !NV_IS_CONSOLE_MAPPED(nv, phys)) {
        console_report(nv, phys, w, h, pitch, "not at BAR1 or BAR2+16M: not this GPU's console");
        return;
    }
    console_report(nv, phys, w, h, pitch, (phys == nv->bars[NV_GPU_BAR_INDEX_FB].cpu_address) ?
                   "BAR1 base: the RM keeps the console's BAR1 mapping" :
                   "BAR2+16M: this GPU's console, but the RM will not keep a BAR1 mapping for it");
    *pPhysicalAddress = phys;
    *pFbWidth = w;
    *pFbHeight = h;
    *pFbDepth = d;
    *pFbPitch = pitch;
    *pFbSize = (NvU64)h * pitch;
}

/* SMMU stream IDs exist only on Tegra; for a dGPU the fields stay as the probe left them, as on Linux. */
void NV_API_CALL nv_get_disp_smmu_stream_ids(nv_state_t *nv, NvU32 *dispIsoStreamId, NvU32 *dispNisoStreamId)
{
    *dispIsoStreamId = nv->iommus.dispIsoStreamId;
    *dispNisoStreamId = nv->iommus.dispNisoStreamId;
}
