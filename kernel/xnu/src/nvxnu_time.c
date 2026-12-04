/*
 * XNU layer for NVIDIA's RM (K0e): delays and clocks, with Linux's rules (kernel-open nv-time.h, K0b §3):
 *  - in the ISR (D-K13: rm_isr on the workloop counts as Linux's hard IRQ), a delay above NV_MAX_ISR_DELAY_US/MS
 *    is refused with NV_ERR_GENERIC instead of stalling;
 *  - os_delay sleeps when the caller may sleep and busy-waits otherwise, and never returns early;
 *  - os_delay_us always busy-waits.
 */
#include "os-interface.h"
#include "nv.h"
#include "nvxnu_internal.h"

int nvxnu_sleep_ms(unsigned int ms)
{
    unsigned long long end;

    if (nvxnu_in_isr() && ms > NV_MAX_ISR_DELAY_MS)
        return -1;
    if (!nvxnu_may_sleep()) {
        while (ms--)
            nvxnu_kpi_spin_delay_us(1000);
        return 0;
    }
    end = nvxnu_kpi_uptime_ns() + (unsigned long long)ms * 1000000ull;
    nvxnu_kpi_sleep_ms(ms);
    while (nvxnu_kpi_uptime_ns() < end) /* a sleep may wake early; Linux finishes with a busy wait */
        nvxnu_kpi_spin_delay_us(1);
    return 0;
}

NV_STATUS NV_API_CALL os_delay(NvU32 MilliSeconds)
{
    return nvxnu_sleep_ms(MilliSeconds) == 0 ? NV_OK : NV_ERR_GENERIC;
}

NV_STATUS NV_API_CALL os_delay_us(NvU32 MicroSeconds)
{
    if (nvxnu_in_isr() && MicroSeconds > NV_MAX_ISR_DELAY_US)
        return NV_ERR_GENERIC;
    nvxnu_kpi_spin_delay_us(MicroSeconds);
    return NV_OK;
}

NV_STATUS NV_API_CALL os_get_system_time(NvU32 *seconds, NvU32 *useconds)
{
    unsigned long long s;
    unsigned int us;

    nvxnu_kpi_wall_time(&s, &us);
    *seconds = (NvU32)s;
    *useconds = us;
    return NV_OK;
}

/* Linux answers from jiffies; XNU's uptime clock is finer and just as monotonic. The resolution reported is the
 * real one of the clock used, so the RM's timer arithmetic stays consistent. */
NvU64 NV_API_CALL os_get_monotonic_time_ns(void)
{
    return nvxnu_kpi_uptime_ns();
}

NvU64 NV_API_CALL os_get_monotonic_time_ns_hr(void)
{
    return nvxnu_kpi_uptime_ns();
}

NvU64 NV_API_CALL os_get_monotonic_tick_resolution_ns(void)
{
    return nvxnu_kpi_uptime_resolution_ns();
}
