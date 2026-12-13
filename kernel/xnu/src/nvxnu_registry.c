/*
 * XNU layer for NVIDIA's RM (K0e): the registry parameters. NVIDIA's own nv-reg.h defines every NVreg_* variable
 * with its default and the nv_parms[] table the RM reads, when NV_DEFINE_REGISTRY_KEY_TABLE is defined; the header
 * is used unmodified. os_registry_init then does what Linux's does (kernel-open/nvidia/os-registry.c): string keys,
 * CoherentGPUMemoryMode, the RegistryDwords option string, then every table entry into the RM's registry.
 *
 * Linux takes the values from module parameters. Here the source is one boot-arg, NVreg_RegistryDwords, with
 * Linux's syntax ("Key=Value;Key=Value"), parsed by the RM itself.
 */
#define NV_DEFINE_REGISTRY_KEY_TABLE
#include "os-interface.h"
#include "nv.h"
/* nv-reg.h initialises char * with string literals, as kernel-open (built without -Wwrite-strings) expects; the
 * RM's flags add -Wwrite-strings. The header is NVIDIA's and stays unmodified, so the warning is silenced here only. */
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wincompatible-pointer-types-discards-qualifiers"
#else
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdiscarded-qualifiers"
#endif
#include "nv-reg.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#else
#pragma GCC diagnostic pop
#endif
#include "nvxnu_internal.h"

void      NV_API_CALL rm_parse_option_string(nvidia_stack_t *, const char *);
NV_STATUS NV_API_CALL rm_write_registry_dword(nvidia_stack_t *, nv_state_t *, const char *, NvU32);
NV_STATUS NV_API_CALL rm_write_registry_string(nvidia_stack_t *, nv_state_t *, const char *, const char *, NvU32);

static char registry_dwords[512];

/* 1 when the "name=value;..." string s sets name */
static int nvxnu_registry_names(const char *s, const char *name)
{
    NvU32 n = os_string_length(name);

    for (; *s != '\0'; s++)
        if ((s == NVreg_RegistryDwords || s[-1] == ';' || s[-1] == ',' || s[-1] == ' ') &&
            os_mem_cmp((const NvU8 *)s, (const NvU8 *)name, n) == 0 && s[n] == '=')
            return 1;
    return 0;
}

NV_STATUS NV_API_CALL os_registry_init(void)
{
    nv_parm_t *entry;
    unsigned int i;

    if (nvxnu_kpi_boot_arg("NVreg_RegistryDwords", registry_dwords, sizeof(registry_dwords)))
        NVreg_RegistryDwords = registry_dwords;

    if (NVreg_RmNvlinkBandwidth != NULL)
        rm_write_registry_string(NULL, NULL, "RmNvlinkBandwidth", NVreg_RmNvlinkBandwidth,
                                 os_string_length(NVreg_RmNvlinkBandwidth));
    if (NVreg_RmMsg != NULL)
        rm_write_registry_string(NULL, NULL, "RmMsg", NVreg_RmMsg, os_string_length(NVreg_RmMsg));
    if (NVreg_CoherentGPUMemoryMode != NULL)
        NVreg_EnableNUMA = (os_string_compare(NVreg_CoherentGPUMemoryMode, "driver") == 0) ? 0 : 1;

    /* K1 (D-K21): with xnvg=1 the GPU is initialised on the first open of a GPU connection, by a process, after the
     * boot has finished and every volume is mounted; never while macOS starts. */
    if (nvxnu_kpi_k1_level() == 1)
        NVreg_GpuInitOnProbe = NV_GPU_INIT_ON_PROBE_FORCE_OFF;

    /* System sleep keeps every video memory allocation (WindowServer's surfaces, push buffers and semaphores), not
     * only the RM's own: the RM copies them into its temporary file (nvxnu_process.c, pageable kernel memory) at
     * STANDBY. On by default with power management (xnvgpm=0 turns both off); a value in NVreg_RegistryDwords wins. */
    if (nvxnu_kpi_pm_enabled() &&
        (NVreg_RegistryDwords == NULL || !nvxnu_registry_names(NVreg_RegistryDwords, "PreserveVideoMemoryAllocations")))
        NVreg_PreserveVideoMemoryAllocations = 1;

    rm_parse_option_string(NULL, NVreg_RegistryDwords);
    for (i = 0; (entry = &nv_parms[i])->name != NULL; i++)
        rm_write_registry_dword(NULL, NULL, entry->name, *entry->data);
    return NV_OK;
}
