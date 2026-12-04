/*
 * XNU layer for NVIDIA's RM (K0e): the utility half of NVLink's OS interface (nvlink_os.h). There is no NVLink
 * hardware here, but the NVLink core library is linked into the RM and these are plain utilities: memory, strings,
 * a lock, time and sleep. Linux (kernel-open/nvidia/nvlink_linux.c) maps them to kmalloc, strcpy, a semaphore of 1,
 * the raw monotonic clock and nv_sleep_ms. The fabric-management half is generated as honest stubs.
 */
#include "nvlink_os.h"
#include "os-interface.h"
#include "nvxnu_internal.h"

void *nvlink_malloc(NvLength size)                       { return nvxnu_malloc(size); }
void  nvlink_free(void *ptr)                              { nvxnu_free(ptr); }
void *nvlink_memcpy(void *d, const void *s, NvLength n)   { return __builtin_memcpy(d, s, n); }
void *nvlink_memset(void *d, int v, NvLength n)           { return __builtin_memset(d, v, n); }
char *nvlink_strcpy(char *d, const char *s)               { return os_string_copy(d, s); }
int   nvlink_strcmp(const char *a, const char *b)         { return os_string_compare(a, b); }
NvLength nvlink_strlen(const char *s)                     { return os_string_length(s); }
NvU64 nvlink_get_platform_time(void)                      { return nvxnu_kpi_uptime_ns(); }

void nvlink_sleep(unsigned int ms)
{
    if (nvxnu_sleep_ms(ms) != 0)
        nvxnu_logf("NVLink: requested sleep duration %u msec exceeded %u msec\n", ms, 20u);
}

void nvlink_assert(int expression)
{
    if (expression == 0)
        nvxnu_kpi_backtrace("NVLink: Assertion failed!");
}

/* A semaphore of 1, like Linux: the NVLink core takes these from thread context only. */
void *nvlink_allocLock(void)
{
    void *l = os_alloc_semaphore(1);

    if (l == NULL)
        nvxnu_logf("NVLink: Failed to allocate sema!\n");
    return l;
}

void nvlink_acquireLock(void *hLock)
{
    (void)os_acquire_semaphore(hLock);
}

void nvlink_releaseLock(void *hLock)
{
    (void)os_release_semaphore(hLock);
}

void nvlink_freeLock(void *hLock)
{
    if (hLock != NULL)
        os_free_semaphore(hLock);
}
