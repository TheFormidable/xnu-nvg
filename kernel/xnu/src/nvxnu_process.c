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

/* Temporary files back video memory during system sleep (NVreg_PreserveVideoMemoryAllocations, FBSR_TYPE_FILE): at
 * STANDBY the RM writes every VRAM allocation into the file, at RESUME reads it back. A kext has no safe file API, so
 * the "file" is pageable kernel memory (the pager can move it to the swap file while the machine sleeps), in chunks
 * of NVXNU_TMPF_CHUNK made on first write, behind a table that doubles as the file grows. A chunk never written reads
 * back as zeros. The RM uses one file per sleep, from one thread at a time. */
#define NVXNU_TMPF_CHUNK (4ull << 20)

typedef struct {
    void  **chunk;
    NvU64   count;      /* entries in chunk[] */
    NvU64   size;       /* the size the RM asked for: writes and reads stay inside it */
} nvxnu_tmpf_t;

static NvU64 tmpf_written;   /* bytes written since boot, for the sleep log */

NvU64 nvxnu_tmpf_written(void)
{
    return __atomic_load_n(&tmpf_written, __ATOMIC_RELAXED);
}

NV_STATUS NV_API_CALL os_allocate_temporary_file(void **ppFile, NvU64 size)
{
    nvxnu_tmpf_t *f;

    if (ppFile == NULL)
        return NV_ERR_INVALID_ARGUMENT;
    if (!nvxnu_kpi_pm_enabled()) {
        NVXNU_STUB_HIT("os_allocate_temporary_file");
        return NV_ERR_OPERATING_SYSTEM;  /* no power management: as Linux without filesystem access (K0b §3) */
    }
    f = nvxnu_kpi_alloc(sizeof *f);
    if (f == NULL)
        return NV_ERR_NO_MEMORY;
    os_mem_set(f, 0, sizeof *f);
    f->size = size;
    *ppFile = f;
    return NV_OK;
}

static NV_STATUS tmpf_grow(nvxnu_tmpf_t *f, NvU64 need)
{
    NvU64 n = f->count != 0 ? f->count : 16, i;
    void **t;

    if (need <= f->count)
        return NV_OK;
    while (n < need)
        n *= 2;
    t = nvxnu_kpi_alloc(n * sizeof *t);
    if (t == NULL)
        return NV_ERR_NO_MEMORY;
    for (i = 0; i < n; i++)
        t[i] = i < f->count ? f->chunk[i] : NULL;
    if (f->chunk != NULL)
        nvxnu_kpi_free(f->chunk, f->count * sizeof *f->chunk);
    f->chunk = t;
    f->count = n;
    return NV_OK;
}

NV_STATUS NV_API_CALL os_write_file(void *pFile, NvU8 *pBuffer, NvU64 size, NvU64 offset)
{
    nvxnu_tmpf_t *f = pFile;

    if (f == NULL || (pBuffer == NULL && size != 0) || offset > f->size || size > f->size - offset)
        return NV_ERR_INVALID_ARGUMENT;
    __atomic_add_fetch(&tmpf_written, size, __ATOMIC_RELAXED);
    while (size != 0) {
        const NvU64 idx = offset / NVXNU_TMPF_CHUNK, in = offset % NVXNU_TMPF_CHUNK;
        const NvU64 n = size < NVXNU_TMPF_CHUNK - in ? size : NVXNU_TMPF_CHUNK - in;

        if (tmpf_grow(f, idx + 1) != NV_OK)
            return NV_ERR_NO_MEMORY;
        if (f->chunk[idx] == NULL) {
            f->chunk[idx] = nvxnu_kpi_pageable_alloc(NVXNU_TMPF_CHUNK);
            if (f->chunk[idx] == NULL)
                return NV_ERR_NO_MEMORY;
            os_mem_set(f->chunk[idx], 0, (NvU32)NVXNU_TMPF_CHUNK);
        }
        os_mem_copy((NvU8 *)f->chunk[idx] + in, pBuffer, (NvU32)n);
        pBuffer += n;
        offset += n;
        size -= n;
    }
    return NV_OK;
}

NV_STATUS NV_API_CALL os_read_file(void *pFile, NvU8 *pBuffer, NvU64 size, NvU64 offset)
{
    nvxnu_tmpf_t *f = pFile;

    if (f == NULL || (pBuffer == NULL && size != 0) || offset > f->size || size > f->size - offset)
        return NV_ERR_INVALID_ARGUMENT;
    while (size != 0) {
        const NvU64 idx = offset / NVXNU_TMPF_CHUNK, in = offset % NVXNU_TMPF_CHUNK;
        const NvU64 n = size < NVXNU_TMPF_CHUNK - in ? size : NVXNU_TMPF_CHUNK - in;

        if (idx < f->count && f->chunk[idx] != NULL)
            os_mem_copy(pBuffer, (NvU8 *)f->chunk[idx] + in, (NvU32)n);
        else
            os_mem_set(pBuffer, 0, (NvU32)n);
        pBuffer += n;
        offset += n;
        size -= n;
    }
    return NV_OK;
}

void NV_API_CALL os_close_file(void *pFile)
{
    nvxnu_tmpf_t *f = pFile;
    NvU64 i;

    if (f == NULL)
        return;
    for (i = 0; i < f->count; i++)
        if (f->chunk[i] != NULL)
            nvxnu_kpi_pageable_free(f->chunk[i], NVXNU_TMPF_CHUNK);
    if (f->chunk != NULL)
        nvxnu_kpi_free(f->chunk, f->count * sizeof *f->chunk);
    nvxnu_kpi_free(f, sizeof *f);
}
