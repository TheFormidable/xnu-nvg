/*
 * XNU layer for NVIDIA's RM (K0e): the utility half of NVSwitch's OS interface (export_nvswitch.h). There is no
 * NVSwitch here; these are the plain utilities the NVSwitch library linked into the RM uses (memory, strings,
 * printing, time). Linux: kernel-open/nvidia/linux_nvswitch.c. The rest is generated as honest stubs.
 */
#include "export_nvswitch.h"
#include "os-interface.h"
#include "nvxnu_internal.h"

void *nvswitch_os_malloc_trace(NvLength size, const char *file, NvU32 line)
{
    (void)file; (void)line;
    return nvxnu_malloc(size);
}

void  nvswitch_os_free(void *ptr)                                  { nvxnu_free(ptr); }
void *nvswitch_os_memcpy(void *d, const void *s, NvLength n)       { return __builtin_memcpy(d, s, n); }
void *nvswitch_os_memset(void *d, int v, NvLength n)               { return __builtin_memset(d, v, n); }
NvLength nvswitch_os_strlen(const char *s)                         { return os_string_length(s); }
NvU64 nvswitch_os_get_platform_time(void)                          { return nvxnu_kpi_uptime_ns(); }

int nvswitch_os_strncmp(const char *s1, const char *s2, NvLength length)
{
    for (; length > 0; length--, s1++, s2++) {
        if (*s1 != *s2 || *s1 == '\0')
            return (int)(unsigned char)*s1 - (int)(unsigned char)*s2;
    }
    return 0;
}

NvU64 nvswitch_os_get_platform_time_epoch(void)
{
    unsigned long long s;
    unsigned int us;

    nvxnu_kpi_wall_time(&s, &us);
    return s * 1000000000ull + (unsigned long long)us * 1000ull;
}

int nvswitch_os_vsnprintf(char *buf, NvLength size, const char *fmt, va_list arglist)
{
    return nvxnu_kpi_vsnprintf(buf, size, fmt, arglist);
}

int nvswitch_os_snprintf(char *pString, NvLength size, const char *pFormat, ...)
{
    __builtin_va_list ap;
    int n;

    __builtin_va_start(ap, pFormat);
    n = nvxnu_kpi_vsnprintf(pString, size, pFormat, ap);
    __builtin_va_end(ap);
    return n;
}

void nvswitch_os_print(int log_level, const char *pFormat, ...)
{
    __builtin_va_list ap;

    (void)log_level;
    __builtin_va_start(ap, pFormat);
    nvxnu_vlogf(NULL, pFormat, ap);
    __builtin_va_end(ap);
}

/* Linux only forwards these to a tracepoint, and only for a real NVSwitch device. */
void nvswitch_os_report_error(void *os_handle, NvU32 error_code, const char *fmt, ...)
{
    (void)os_handle; (void)error_code; (void)fmt;
}

void nvswitch_os_assert_log(const char *pFormat, ...)
{
    __builtin_va_list ap;

    __builtin_va_start(ap, pFormat);
    nvxnu_vlogf(NULL, pFormat, ap);
    __builtin_va_end(ap);
    nvxnu_kpi_backtrace("NVSwitch: assertion");
}

void nvswitch_os_sleep(unsigned int ms)
{
    if (nvxnu_sleep_ms(ms) != 0)
        nvxnu_logf("NVSwitch: requested sleep duration %u msec exceeded %u msec\n", ms, 20u);
}

NvlStatus nvswitch_os_get_pid(NvU32 *pPid)
{
    if (pPid != NULL)
        *pPid = nvxnu_kpi_current_pid();
    return NVL_SUCCESS;
}

NvlStatus nvswitch_os_get_os_version(NvU32 *pMajorVer, NvU32 *pMinorVer, NvU32 *pBuildNum)
{
    unsigned int a, b, c;

    nvxnu_kpi_os_version(&a, &b, &c);
    if (pMajorVer) *pMajorVer = a;
    if (pMinorVer) *pMinorVer = b;
    if (pBuildNum) *pBuildNum = c;
    return NVL_SUCCESS;
}

void nvswitch_os_override_platform(void *os_handle, NvBool *rtlsim)
{
    (void)os_handle;
    *rtlsim = NV_FALSE; /* never RTL simulation */
}

NvU32 nvswitch_os_mem_read32(const volatile void *pAddress)
{
    return *(const volatile NvU32 *)pAddress;
}

void nvswitch_os_mem_write32(volatile void *pAddress, NvU32 data)
{
    *(volatile NvU32 *)pAddress = data;
}
