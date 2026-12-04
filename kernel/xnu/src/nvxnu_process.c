/*
 * XNU layer for NVIDIA's RM (K0e): the calling process, its rights, and its address space.
 * Linux: kernel-open/nvidia/os-interface.c. macOS has a single PID namespace and no capabilities: where Linux asks
 * for a capability, the answer here is whether the caller is root, which is what that capability protects on macOS.
 */
#include "os-interface.h"
#include "nvxnu_internal.h"

NvU32 NV_API_CALL os_get_current_process(void)
{
    return nvxnu_kpi_current_pid();
}

NvU32 NV_API_CALL os_get_current_process_flags(void)
{
    NvU32 f = OS_CURRENT_PROCESS_FLAG_NONE;
    unsigned int k = nvxnu_kpi_process_flags();

    if (k & NVXNU_PROC_EXITING)
        f |= OS_CURRENT_PROCESS_FLAG_EXITING;
    if (k & NVXNU_PROC_KERNEL)
        f |= OS_CURRENT_PROCESS_FLAG_KERNEL_THREAD;
    return f;
}

void NV_API_CALL os_get_current_process_name(char *buf, NvU32 len)
{
    nvxnu_kpi_process_name(buf, len);
}

/* Linux: CAP_PERFMON (or administrator without it) and CAP_SYS_NICE; anything else is refused. */
NvBool NV_API_CALL os_check_access(RsAccessRight accessRight)
{
    switch (accessRight) {
    case RS_ACCESS_PERFMON:
    case RS_ACCESS_NICE:
        return os_is_administrator();
    default:
        return NV_FALSE;
    }
}

NV_STATUS NV_API_CALL os_get_euid(NvU32 *pSecToken)
{
    *pSecToken = nvxnu_kpi_euid();
    return NV_OK;
}

/* A referenced process, as Linux returns a referenced struct pid: the identity survives PID reuse. */
void *NV_API_CALL os_get_pid_info(void)
{
    return nvxnu_kpi_proc_ref();
}

void NV_API_CALL os_put_pid_info(void *pid_info)
{
    if (pid_info != NULL)
        nvxnu_kpi_proc_rele(pid_info);
}

NV_STATUS NV_API_CALL os_find_ns_pid(void *pid_info, NvU32 *ns_pid)
{
    if (pid_info == NULL || ns_pid == NULL)
        return NV_ERR_INVALID_ARGUMENT;
    *ns_pid = nvxnu_kpi_proc_pid(pid_info);
    return (*ns_pid == 0) ? NV_ERR_OBJECT_NOT_FOUND : NV_OK;
}

/* One PID namespace on macOS: every process is in the initial one. */
NvBool NV_API_CALL os_is_init_ns(void)
{
    return NV_TRUE;
}

NV_STATUS NV_API_CALL os_memcpy_from_user(void *to, const void *from, NvU32 n)
{
    return nvxnu_kpi_copyin(from, to, n) == 0 ? NV_OK : NV_ERR_INVALID_ADDRESS;
}

NV_STATUS NV_API_CALL os_memcpy_to_user(void *to, const void *from, NvU32 n)
{
    return nvxnu_kpi_copyout(from, to, n) == 0 ? NV_OK : NV_ERR_INVALID_ADDRESS;
}

NvU64 NV_API_CALL os_get_max_user_va(void)
{
    return nvxnu_kpi_max_user_va();
}

/* Linux: refused when the caller may not sleep, else WBINVD on every CPU. Without a KPI for the latter, the honest
 * answer is NV_ERR_NOT_SUPPORTED (see os_flush_cpu_cache_all). */
NV_STATUS NV_API_CALL os_flush_user_cache(void)
{
    if (!nvxnu_may_sleep())
        return NV_ERR_NOT_SUPPORTED;
    return os_flush_cpu_cache_all();
}

/* Linux takes the VT console lock around display handover. macOS has no VT console a kext can lock or must keep
 * away from the display; there is nothing to exclude, so both are empty. */
void NV_API_CALL os_disable_console_access(void) { }
void NV_API_CALL os_enable_console_access(void) { }

/* Temporary files back video memory during suspend when NVreg_PreserveVideoMemoryAllocations is set. A kext has no
 * safe file API, so this layer behaves as Linux without filesystem access: allocation fails with
 * NV_ERR_OPERATING_SYSTEM and reads and writes are not supported (K0b §3). */
NV_STATUS NV_API_CALL os_allocate_temporary_file(void **ppFile, NvU64 size)
{
    (void)ppFile; (void)size;
    NVXNU_STUB_HIT("os_allocate_temporary_file");
    return NV_ERR_OPERATING_SYSTEM;
}

NV_STATUS NV_API_CALL os_read_file(void *pFile, NvU8 *pBuffer, NvU64 size, NvU64 offset)
{
    (void)pFile; (void)pBuffer; (void)size; (void)offset;
    return NV_ERR_NOT_SUPPORTED;
}

NV_STATUS NV_API_CALL os_write_file(void *pFile, NvU8 *pBuffer, NvU64 size, NvU64 offset)
{
    (void)pFile; (void)pBuffer; (void)size; (void)offset;
    return NV_ERR_NOT_SUPPORTED;
}

void NV_API_CALL os_close_file(void *pFile)
{
    (void)pFile;
}
