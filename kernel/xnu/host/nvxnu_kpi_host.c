/*
 * D-K14 conformance harness: nvxnu_kpi.h on a Linux host, with pthreads. Test-only; never part of the kext.
 *
 * It does not simulate a GPU or the RM. It only stands in for XNU so the NVIDIA side of the layer can be run and
 * its return codes compared with Linux's. "Interrupts disabled" and "inside rm_isr" are per-thread flags the test
 * sets, which is exactly what the layer asks XNU.
 */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "nvxnu_kpi.h"

static __thread int t_irq_off, t_in_isr;
static pthread_mutex_t g_mtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_cond = PTHREAD_COND_INITIALIZER;
static unsigned long long g_gen;

char nvxnu_host_log[65536];
size_t nvxnu_host_log_len;
int nvxnu_host_superuser;

int  nvxnu_kpi_at_interrupt(void)         { return 0; }
int  nvxnu_kpi_interrupts_enabled(void)   { return !t_irq_off; }
int  nvxnu_kpi_set_interrupts(int enable) { int prev = !t_irq_off; t_irq_off = !enable; return prev; }
int  nvxnu_kpi_thread_in_isr(void)        { return t_in_isr; }
void nvxnu_kpi_isr_enter(void)            { t_in_isr++; }
void nvxnu_kpi_isr_exit(void)             { t_in_isr--; }

void *nvxnu_kpi_alloc(unsigned long long size)         { return malloc(size); }
void  nvxnu_kpi_free(void *p, unsigned long long size) { (void)size; free(p); }

void *nvxnu_kpi_spin_alloc(void)
{
    pthread_mutex_t *m = malloc(sizeof(*m));
    if (m) pthread_mutex_init(m, NULL);
    return m;
}
void nvxnu_kpi_spin_free(void *l)   { pthread_mutex_destroy(l); free(l); }
void nvxnu_kpi_spin_lock(void *l)   { pthread_mutex_lock(l); }
int  nvxnu_kpi_spin_try(void *l)    { return pthread_mutex_trylock(l) == 0; }
void nvxnu_kpi_spin_unlock(void *l) { pthread_mutex_unlock(l); }

int nvxnu_kpi_spin_sleep(void *l, const void *event, int interruptible)
{
    unsigned long long gen0;
    (void)event; (void)interruptible;
    if (t_irq_off) abort(); /* sleeping with interrupts disabled is a bug on XNU: fail loudly here too */
    pthread_mutex_lock(&g_mtx);
    gen0 = g_gen;
    pthread_mutex_unlock(l);
    while (g_gen == gen0)
        pthread_cond_wait(&g_cond, &g_mtx);
    pthread_mutex_unlock(&g_mtx);
    pthread_mutex_lock(l);
    return 0;
}

void nvxnu_kpi_wakeup(const void *event, int one)
{
    (void)event; (void)one;
    pthread_mutex_lock(&g_mtx);
    g_gen++;
    pthread_cond_broadcast(&g_cond);
    pthread_mutex_unlock(&g_mtx);
}

void *nvxnu_kpi_rw_alloc(void)
{
    pthread_rwlock_t *l = malloc(sizeof(*l));
    if (l) pthread_rwlock_init(l, NULL);
    return l;
}
void nvxnu_kpi_rw_free(void *l)            { pthread_rwlock_destroy(l); free(l); }
void nvxnu_kpi_rw_lock_shared(void *l)     { pthread_rwlock_rdlock(l); }
void nvxnu_kpi_rw_lock_exclusive(void *l)  { pthread_rwlock_wrlock(l); }
int  nvxnu_kpi_rw_try_shared(void *l)      { return pthread_rwlock_tryrdlock(l) == 0; }
int  nvxnu_kpi_rw_try_exclusive(void *l)   { return pthread_rwlock_trywrlock(l) == 0; }
void nvxnu_kpi_rw_unlock_shared(void *l)   { pthread_rwlock_unlock(l); }
void nvxnu_kpi_rw_unlock_exclusive(void *l){ pthread_rwlock_unlock(l); }

unsigned long long nvxnu_kpi_uptime_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC_RAW, &ts);
    return (unsigned long long)ts.tv_sec * 1000000000ull + (unsigned long long)ts.tv_nsec;
}
unsigned long long nvxnu_kpi_uptime_resolution_ns(void) { return 1; }
void nvxnu_kpi_wall_time(unsigned long long *sec, unsigned int *usec)
{
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    *sec = (unsigned long long)ts.tv_sec;
    *usec = (unsigned int)(ts.tv_nsec / 1000);
}
void nvxnu_kpi_spin_delay_us(unsigned int us)
{
    unsigned long long end = nvxnu_kpi_uptime_ns() + (unsigned long long)us * 1000ull;
    while (nvxnu_kpi_uptime_ns() < end)
        ;
}
void nvxnu_kpi_sleep_ms(unsigned int ms) { usleep(ms * 1000u); }

unsigned int nvxnu_kpi_cpu_count(void)  { return (unsigned int)sysconf(_SC_NPROCESSORS_CONF); }
unsigned int nvxnu_kpi_cpu_number(void) { return (unsigned int)sched_getcpu(); }
int nvxnu_kpi_flush_cache_all(void)     { return -1; }
unsigned long long nvxnu_kpi_tsc_frequency_hz(void) { return 0; }

int nvxnu_kpi_vsnprintf(char *buf, unsigned long size, const char *fmt, __builtin_va_list ap)
{
    return vsnprintf(buf, size, fmt, ap);
}
void nvxnu_kpi_log(const char *text)
{
    size_t n = strlen(text);
    if (nvxnu_host_log_len + n < sizeof(nvxnu_host_log)) {
        memcpy(nvxnu_host_log + nvxnu_host_log_len, text, n + 1);
        nvxnu_host_log_len += n;
    }
}
void nvxnu_kpi_backtrace(const char *why) { nvxnu_kpi_log(why); nvxnu_kpi_log("\n"); }
void nvxnu_kpi_panic(const char *why)     { fprintf(stderr, "panic: %s\n", why); abort(); }

int nvxnu_kpi_is_superuser(void)        { return nvxnu_host_superuser; }
unsigned int nvxnu_kpi_current_pid(void) { return (unsigned int)getpid(); }
int nvxnu_kpi_random(void *buf, unsigned int size)
{
    unsigned int i;
    for (i = 0; i < size; i++) ((unsigned char *)buf)[i] = (unsigned char)rand();
    return 0;
}
void nvxnu_kpi_os_version(unsigned int *a, unsigned int *b, unsigned int *c) { *a = 0; *b = 0; *c = 0; }

unsigned int nvxnu_host_euid = 501;
const char *nvxnu_host_registry_dwords;

unsigned int nvxnu_kpi_euid(void)          { return nvxnu_host_euid; }
unsigned int nvxnu_kpi_process_flags(void) { return 0; }
void nvxnu_kpi_process_name(char *buf, unsigned int len)
{
    if (len) { strncpy(buf, "test_conformance", len - 1); buf[len - 1] = 0; }
}
/* Stand-in for a referenced process: a heap cell holding the pid. */
void *nvxnu_kpi_proc_ref(void)
{
    unsigned int *p = malloc(sizeof(*p));
    if (p) *p = (unsigned int)getpid();
    return p;
}
void nvxnu_kpi_proc_rele(void *proc)          { free(proc); }
unsigned int nvxnu_kpi_proc_pid(void *proc)   { return *(unsigned int *)proc; }

/* The host test has no separate user address space: NULL stands for an unmapped user address. */
int nvxnu_kpi_copyin(const void *u, void *k, unsigned long long n)  { if (!u) return -1; memcpy(k, u, n); return 0; }
int nvxnu_kpi_copyout(const void *k, void *u, unsigned long long n) { if (!u) return -1; memcpy(u, k, n); return 0; }
unsigned long long nvxnu_kpi_max_user_va(void) { return 0x00007FFFFFE00000ull; }

int nvxnu_kpi_boot_arg(const char *name, char *buf, unsigned int size)
{
    if (strcmp(name, "NVreg_RegistryDwords") != 0 || nvxnu_host_registry_dwords == NULL || size == 0)
        return 0;
    strncpy(buf, nvxnu_host_registry_dwords, size - 1);
    buf[size - 1] = 0;
    return 1;
}
