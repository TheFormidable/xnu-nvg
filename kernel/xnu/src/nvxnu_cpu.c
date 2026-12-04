/* XNU layer for NVIDIA's RM (K0e): CPU queries and cache maintenance. */
#include "os-interface.h"
#include "nvxnu_internal.h"

NvU32 NV_API_CALL os_get_cpu_count(void)
{
    return nvxnu_kpi_cpu_count();
}

/* Only meaningful while the caller cannot migrate, as on Linux (get_cpu/put_cpu around the read).
 * D-K38: Linux runs rm_isr in hard-IRQ context, pinned to one CPU, and the RM keys its lockless ISR thread state by
 * CPU number (threadStateInitISRLockless / threadStateFreeISRLockless). Here rm_isr runs on the GPU's work loop
 * thread (D-K13), which XNU may migrate between the two calls: the tenth K1 boot logged "pThreadNode->cpuNum ==
 * osGetCurrentProcessorNumber()" nine times, and the state stored under one CPU was then looked up under another.
 * Inside rm_isr the layer answers with the thread's ISR slot instead, stable for the whole call and unique among
 * the threads inside rm_isr at that moment, as a CPU is on Linux. */
NvU32 NV_API_CALL os_get_cpu_number(void)
{
    int slot = nvxnu_kpi_isr_slot();
    NvU32 cpus = nvxnu_kpi_cpu_count();

    if (slot >= 0 && (NvU32)slot < cpus)
        return (NvU32)slot;
    return nvxnu_kpi_cpu_number();
}

void NV_API_CALL os_flush_cpu_write_combine_buffer(void)
{
    __asm__ __volatile__("sfence" ::: "memory");
}

/* Linux writes back and invalidates the caches of every CPU. If XNU offers a third-party kext no way to run that
 * on all CPUs, the honest answer is NV_ERR_NOT_SUPPORTED, not a flush of the current CPU passed off as complete. */
NV_STATUS NV_API_CALL os_flush_cpu_cache_all(void)
{
    if (nvxnu_kpi_flush_cache_all() != 0) {
        NVXNU_STUB_HIT("os_flush_cpu_cache_all");
        return NV_ERR_NOT_SUPPORTED;
    }
    return NV_OK;
}

/* Linux measures it (cpufreq, or the TSC over 250 ms); XNU already knows the TSC frequency. 0 if it does not. */
NvU64 NV_API_CALL os_get_cpu_frequency(void)
{
    return nvxnu_kpi_tsc_frequency_hz();
}
