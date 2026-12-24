/*
 * D-K14 conformance harness: nvxnu_kpi.h on a Linux or Darwin host, with pthreads. Test-only; never part of the kext.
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
#include <stdint.h>
#include <errno.h>
#include <time.h>
#include <unistd.h>
#include "nvxnu_kpi.h"

static __thread int t_irq_off, t_in_isr, t_in_atomic;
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
int  nvxnu_kpi_isr_slot(void)             { return t_in_isr > 0 ? 0 : -1; }
int  nvxnu_kpi_thread_in_atomic(void)     { return t_in_atomic; }
void nvxnu_kpi_atomic_enter(void)         { t_in_atomic++; }
void nvxnu_kpi_atomic_exit(void)          { t_in_atomic--; }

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
unsigned int nvxnu_kpi_cpu_number(void)
{
#if defined(__APPLE__)
    /* Darwin has no sched_getcpu; host tests do not model CPU affinity or migration. */
    return 0;
#else
    return (unsigned int)sched_getcpu();
#endif
}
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
unsigned long long nvxnu_host_ram = 32ull << 30;
unsigned long long nvxnu_kpi_ram_bytes(void) { return nvxnu_host_ram; }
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

int nvxnu_host_ddc = -1;     /* nvgddc as the host test sets it; -1: absent */
int nvxnu_host_rmcons = -1;  /* xnvgrmcons as the host test sets it; -1: absent */
int nvxnu_kpi_boot_int(const char *name, int dflt)
{
    if (strcmp(name, "xnvgrmcons") == 0 && nvxnu_host_rmcons >= 0)
        return nvxnu_host_rmcons;
    if (strcmp(name, "nvgddc") == 0 && nvxnu_host_ddc >= 0)
        return nvxnu_host_ddc;
    return dflt;
}

int nvxnu_kpi_boot_arg(const char *name, char *buf, unsigned int size)
{
    if (strcmp(name, "NVreg_RegistryDwords") != 0 || nvxnu_host_registry_dwords == NULL || size == 0)
        return 0;
    strncpy(buf, nvxnu_host_registry_dwords, size - 1);
    buf[size - 1] = 0;
    return 1;
}

int nvxnu_kpi_spin_sleep_timeout(void *l, const void *event, int interruptible, unsigned long long timeout_ns)
{
    unsigned long long gen0;
    struct timespec ts;
    int r = 0;
    (void)event; (void)interruptible;
    if (t_irq_off) abort();
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += (time_t)(timeout_ns / 1000000000ull);
    ts.tv_nsec += (long)(timeout_ns % 1000000000ull);
    if (ts.tv_nsec >= 1000000000L) { ts.tv_sec++; ts.tv_nsec -= 1000000000L; }
    pthread_mutex_lock(&g_mtx);
    gen0 = g_gen;
    pthread_mutex_unlock(l);
    while (g_gen == gen0 && r == 0)
        if (pthread_cond_timedwait(&g_cond, &g_mtx, &ts) != 0) r = 2;
    pthread_mutex_unlock(&g_mtx);
    pthread_mutex_lock(l);
    return r;
}

/* Timers: one worker thread per timer, waiting for a deadline under a condition variable. */
struct host_timer {
    void (*fn)(void *);
    void *arg;
    pthread_t th;
    pthread_mutex_t m;
    pthread_cond_t c;
    int armed, running, quit;
    unsigned long long deadline;
};

static void *host_timer_thread(void *p)
{
    struct host_timer *t = p;
    pthread_mutex_lock(&t->m);
    while (!t->quit) {
        if (!t->armed) { pthread_cond_wait(&t->c, &t->m); continue; }
        if (nvxnu_kpi_uptime_ns() < t->deadline) {
            pthread_mutex_unlock(&t->m);
            usleep(100);
            pthread_mutex_lock(&t->m);
            continue;
        }
        t->armed = 0;
        t->running = 1;
        pthread_mutex_unlock(&t->m);
        t->fn(t->arg);
        pthread_mutex_lock(&t->m);
        t->running = 0;
        pthread_cond_broadcast(&t->c);
    }
    pthread_mutex_unlock(&t->m);
    return NULL;
}

void *nvxnu_kpi_timer_alloc(void (*fn)(void *arg), void *arg)
{
    struct host_timer *t = calloc(1, sizeof(*t));
    if (!t) return NULL;
    t->fn = fn; t->arg = arg;
    pthread_mutex_init(&t->m, NULL);
    pthread_cond_init(&t->c, NULL);
    pthread_create(&t->th, NULL, host_timer_thread, t);
    return t;
}

void nvxnu_kpi_timer_arm(void *timer, unsigned long long delay_ns)
{
    struct host_timer *t = timer;
    pthread_mutex_lock(&t->m);
    t->deadline = nvxnu_kpi_uptime_ns() + delay_ns;
    t->armed = 1;
    pthread_cond_broadcast(&t->c);
    pthread_mutex_unlock(&t->m);
}

void nvxnu_kpi_timer_cancel_wait(void *timer)
{
    struct host_timer *t = timer;
    pthread_mutex_lock(&t->m);
    t->armed = 0;
    while (t->running)
        pthread_cond_wait(&t->c, &t->m);
    t->armed = 0;  /* a callback that re-armed itself while running is cancelled too */
    pthread_mutex_unlock(&t->m);
}

void nvxnu_kpi_timer_free(void *timer)
{
    struct host_timer *t = timer;
    pthread_mutex_lock(&t->m);
    t->quit = 1;
    pthread_cond_broadcast(&t->c);
    pthread_mutex_unlock(&t->m);
    pthread_join(t->th, NULL);
    pthread_mutex_destroy(&t->m);
    pthread_cond_destroy(&t->c);
    free(t);
}

/* --- PCI: one configuration space the test fills in (domain 0, bus 1, slot 0, function 0). It holds only the
 * bytes the test writes; it is a fixture for the layer's configuration-space code, not a GPU. ------------------ */
unsigned char nvxnu_host_pci_cfg[4096];
int nvxnu_host_pci_present;
int nvxnu_host_notebook;
/* the card's audio function (domain 0, bus 1, slot 0, function 1), present only when a test asks for it */
unsigned char nvxnu_host_pci_cfg_audio[4096];
int nvxnu_host_pci_audio_present;

void *nvxnu_kpi_pci_find(unsigned int domain, unsigned int bus, unsigned int slot, unsigned int function,
                         unsigned short *vendor, unsigned short *device)
{
    if (nvxnu_host_pci_audio_present && domain == 0 && bus == 1 && slot == 0 && function == 1) {
        *vendor = (unsigned short)(nvxnu_host_pci_cfg_audio[0] | nvxnu_host_pci_cfg_audio[1] << 8);
        *device = (unsigned short)(nvxnu_host_pci_cfg_audio[2] | nvxnu_host_pci_cfg_audio[3] << 8);
        return nvxnu_host_pci_cfg_audio;
    }
    if (!nvxnu_host_pci_present || domain != 0 || bus != 1 || slot != 0 || function != 0)
        return NULL;
    *vendor = (unsigned short)(nvxnu_host_pci_cfg[0] | nvxnu_host_pci_cfg[1] << 8);
    *device = (unsigned short)(nvxnu_host_pci_cfg[2] | nvxnu_host_pci_cfg[3] << 8);
    return nvxnu_host_pci_cfg;
}

int nvxnu_kpi_pci_cfg_read(void *dev, unsigned int offset, unsigned int size, unsigned int *value)
{
    unsigned char *c = dev;
    unsigned int i, v = 0;
    if (dev == NULL || offset + size > sizeof(nvxnu_host_pci_cfg) || (offset & (size - 1)) != 0)
        return -1;
    for (i = 0; i < size; i++) v |= (unsigned int)c[offset + i] << (8 * i);
    *value = v;
    return 0;
}

int nvxnu_kpi_pci_cfg_write(void *dev, unsigned int offset, unsigned int size, unsigned int value)
{
    unsigned char *c = dev;
    unsigned int i;
    if (dev == NULL || offset + size > sizeof(nvxnu_host_pci_cfg) || (offset & (size - 1)) != 0)
        return -1;
    for (i = 0; i < size; i++) c[offset + i] = (unsigned char)(value >> (8 * i));
    return 0;
}

void nvxnu_kpi_pci_release_all(void) { }

/* K0f: the probed device's resources are what the test puts in nvxnu_host_pci_info (a fixture, not a GPU). */
struct nvxnu_pci_info nvxnu_host_pci_info;
int nvxnu_host_pci_enabled, nvxnu_host_pci_master, nvxnu_host_pci_enable_fail;

int nvxnu_kpi_pci_info(void *os_device, struct nvxnu_pci_info *info)
{
    if (os_device == NULL)
        return -1;
    *info = nvxnu_host_pci_info;
    return 0;
}

int nvxnu_kpi_pci_enable(void *os_device)
{
    (void)os_device;
    if (nvxnu_host_pci_enable_fail)
        return -1;
    nvxnu_host_pci_enabled = 1;
    return 0;
}

void nvxnu_kpi_pci_set_master(void *os_device, int on) { (void)os_device; nvxnu_host_pci_master = on; }
void nvxnu_kpi_pci_set_model(void *os_device, const char *name) { (void)os_device; (void)name; }

int nvxnu_host_pci_flr_count, nvxnu_host_pci_flr_result;
int nvxnu_kpi_pci_flr(void *os_device)
{
    (void)os_device;
    nvxnu_host_pci_flr_count++;
    return nvxnu_host_pci_flr_result;
}

/* Interrupts: no hardware raises them; nvxnu_host_irq_fire runs the handler on the calling thread the way the work
 * loop would, once enabled. Attach fails when the test says the device has no interrupt. */
struct host_irq { void (*handler)(void *); void *arg; int enabled; };
int nvxnu_host_irq_none, nvxnu_host_irq_live, nvxnu_host_irq_last_msi;
struct host_irq *nvxnu_host_irq_last;

void *nvxnu_kpi_irq_attach(void *os_device, int want_msi, void (*handler)(void *arg), void *arg, int *is_msi)
{
    struct host_irq *q;
    (void)os_device;
    if (nvxnu_host_irq_none || (q = calloc(1, sizeof(*q))) == NULL)
        return NULL;
    q->handler = handler; q->arg = arg;
    *is_msi = nvxnu_host_irq_last_msi = want_msi && nvxnu_host_pci_info.has_msi;
    nvxnu_host_irq_live++;
    nvxnu_host_irq_last = q;
    return q;
}
void nvxnu_kpi_irq_enable(void *irq) { ((struct host_irq *)irq)->enabled = 1; }
void nvxnu_kpi_irq_disable(void *irq) { ((struct host_irq *)irq)->enabled = 0; }
/* the work loop's runAction: the handler once, on the calling thread */
int nvxnu_host_irq_kicks;
void nvxnu_kpi_irq_kick(void *irq)
{
    struct host_irq *q = irq;
    nvxnu_host_irq_kicks++;
    if (q->enabled)
        q->handler(q->arg);
}
void nvxnu_kpi_irq_detach(void *irq)
{
    if (irq == nvxnu_host_irq_last)
        nvxnu_host_irq_last = NULL;
    free(irq);
    nvxnu_host_irq_live--;
}
int nvxnu_host_irq_fire(void)
{
    if (nvxnu_host_irq_last == NULL || !nvxnu_host_irq_last->enabled)
        return 0;
    nvxnu_host_irq_last->handler(nvxnu_host_irq_last->arg);
    return 1;
}

/* --- kernel threads: detached pthreads --- */
struct host_thread { void (*fn)(void *); void *arg; };
static void *host_thread_main(void *p)
{
    struct host_thread t = *(struct host_thread *)p;
    free(p);
    t.fn(t.arg);
    return NULL;
}
int nvxnu_kpi_thread_start(void (*fn)(void *arg), void *arg)
{
    pthread_t th;
    pthread_attr_t a;
    struct host_thread *t = malloc(sizeof(*t));
    int r;
    if (t == NULL) return -1;
    t->fn = fn; t->arg = arg;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    r = pthread_create(&th, &a, host_thread_main, t);
    pthread_attr_destroy(&a);
    if (r != 0) { free(t); return -1; }
    return 0;
}
unsigned long long nvxnu_kpi_thread_id(void)
{
#if defined(__APPLE__)
    uint64_t id = 0;
    (void)pthread_threadid_np(NULL, &id);
    return (unsigned long long)id;
#else
    return (unsigned long long)gettid();
#endif
}

/* --- platform --- */
int nvxnu_kpi_is_notebook(void) { return nvxnu_host_notebook; }
const char *nvxnu_kpi_os_version_string(void) { return "host conformance"; }

/* --- boot console and files: what the test sets --- */
unsigned long long nvxnu_host_console_phys;  /* 0: no boot console */
const char *nvxnu_host_fw_dir;               /* host directory standing in for NVXNU_FW_DIR; NULL: no files */
int nvxnu_host_files_live;
int nvxnu_host_k1_level;
char nvxnu_host_last_crumb[96];
int nvxnu_host_crumbs;

int nvxnu_kpi_boot_console(unsigned long long *phys, unsigned int *width, unsigned int *height,
                           unsigned int *depth, unsigned int *pitch)
{
    if (nvxnu_host_console_phys == 0)
        return 0;
    *phys = nvxnu_host_console_phys; *width = 1920; *height = 1080; *depth = 32; *pitch = 7680;
    return 1;
}

int nvxnu_host_console_moves, nvxnu_host_console_mode = 1, nvxnu_host_console_silenced;
int nvxnu_kpi_console_rebase(unsigned long long old_base, unsigned long long old_size, unsigned long long new_base)
{
    unsigned long long phys = nvxnu_host_console_phys & ~3ull;
    if (nvxnu_host_console_phys == 0 || phys < old_base || phys - old_base >= old_size ||
        (nvxnu_host_console_mode != 1 && nvxnu_host_console_mode != 2))
        return 0;
    if (nvxnu_host_console_mode == 1) {
        nvxnu_host_console_silenced++;
        return 2;
    }
    nvxnu_host_console_phys = (new_base + (phys - old_base)) | (nvxnu_host_console_phys & 3ull);
    nvxnu_host_console_moves++;
    return 1;
}

int nvxnu_host_console_quiet;   /* 1 while silenced by nvxnu_kpi_console_quiet */
int nvxnu_kpi_console_quiet(unsigned long long base, unsigned long long size, int quiet)
{
    unsigned long long phys = nvxnu_host_console_phys & ~3ull;
    if (nvxnu_host_console_phys == 0 || phys < base || phys - base >= size || nvxnu_host_console_mode != 1)
        return 0;
    nvxnu_host_console_quiet = quiet ? 1 : 0;
    return quiet ? 2 : 1;
}

int nvxnu_host_fw_stat_calls, nvxnu_host_booting_left;
int nvxnu_kpi_booting(void) { return nvxnu_host_booting_left > 0 ? nvxnu_host_booting_left-- : 0; }
int nvxnu_kpi_file_stat(const char *path, unsigned int *size)
{
    const char *base = strrchr(path, '/');
    char host[1024];
    FILE *f;
    long n;

    nvxnu_host_fw_stat_calls++;
    if (nvxnu_host_fw_dir == NULL || base == NULL)
        return ENOENT;
    snprintf(host, sizeof(host), "%s/%s", nvxnu_host_fw_dir, base + 1);
    f = fopen(host, "rb");
    if (f == NULL)
        return ENOENT;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fclose(f);
    if (size != NULL)
        *size = (unsigned int)n;
    return 0;
}

/* The layer always asks under "/Library/Application Support/xnu-nvg/firmware/<version>/": only the file name is kept
 * and looked up in nvxnu_host_fw_dir. Same errors as the XNU side: ENOENT, EFBIG over max, EINVAL when empty. */
int nvxnu_kpi_file_read(const char *path, unsigned long long max, const void **data, unsigned int *size, void **handle)
{
    const char *base = strrchr(path, '/');
    char host[1024];
    FILE *f;
    long n;
    void *buf;

    if (nvxnu_host_fw_dir == NULL || base == NULL)
        return ENOENT;
    snprintf(host, sizeof(host), "%s/%s", nvxnu_host_fw_dir, base + 1);
    f = fopen(host, "rb");
    if (f == NULL)
        return ENOENT;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0 || (unsigned long long)n > max) {
        fclose(f);
        return n <= 0 ? EINVAL : EFBIG;
    }
    buf = malloc((size_t)n);
    if (buf == NULL || fread(buf, 1, (size_t)n, f) != (size_t)n) {
        free(buf);
        fclose(f);
        return EIO;
    }
    fclose(f);
    *data = buf; *size = (unsigned int)n; *handle = buf;
    nvxnu_host_files_live++;
    return 0;
}

void nvxnu_kpi_file_release(void *handle) { free(handle); nvxnu_host_files_live--; }

/* SHA-1 (FIPS 180-4), the host stand-in for libkern's SHA1Init/Update/Final. */
static uint32_t rol32(uint32_t x, int n) { return (x << n) | (x >> (32 - n)); }
void nvxnu_kpi_sha1(const void *data, unsigned int size, unsigned char digest[20])
{
    uint32_t h[5] = { 0x67452301u, 0xefcdab89u, 0x98badcfeu, 0x10325476u, 0xc3d2e1f0u };
    const unsigned char *p = data;
    unsigned long long bits = (unsigned long long)size * 8;
    unsigned long long total = ((unsigned long long)size + 9 + 63) / 64 * 64, off;
    unsigned char blk[64];
    uint32_t w[80];
    int i;

    for (off = 0; off < total; off += 64) {
        for (i = 0; i < 64; i++) {
            unsigned long long k = off + (unsigned long long)i;
            blk[i] = k < size ? p[k] : k == size ? 0x80 : 0;
            if (k >= total - 8)
                blk[i] = (unsigned char)(bits >> (8 * (total - 1 - k)));
        }
        for (i = 0; i < 16; i++)
            w[i] = (uint32_t)blk[4 * i] << 24 | (uint32_t)blk[4 * i + 1] << 16 | (uint32_t)blk[4 * i + 2] << 8 | blk[4 * i + 3];
        for (i = 16; i < 80; i++)
            w[i] = rol32(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (i = 0; i < 80; i++) {
            uint32_t fn, k;
            if (i < 20)      { fn = (b & c) | (~b & d);          k = 0x5a827999u; }
            else if (i < 40) { fn = b ^ c ^ d;                   k = 0x6ed9eba1u; }
            else if (i < 60) { fn = (b & c) | (b & d) | (c & d); k = 0x8f1bbcdcu; }
            else             { fn = b ^ c ^ d;                   k = 0xca62c1d6u; }
            uint32_t t = rol32(a, 5) + fn + e + k + w[i];
            e = d; d = c; c = rol32(b, 30); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    for (i = 0; i < 20; i++)
        digest[i] = (unsigned char)(h[i / 4] >> (24 - 8 * (i % 4)));
}

int nvxnu_kpi_k1_level(void) { return nvxnu_host_k1_level; }

/* the page attribute table: a fixture the tests set (0 and not read by default) */
unsigned long long nvxnu_host_pat = 0;
int nvxnu_host_pat_ok = 0;
int nvxnu_kpi_pat(unsigned long long *found, unsigned long long *now, int *changed)
{
    *found = *now = nvxnu_host_pat_ok ? nvxnu_host_pat : 0;
    *changed = 0;
    return nvxnu_host_pat_ok;
}

/* D-K32 fixtures: the bridge's configuration space, the ranges other devices use, the boot-arg. */
unsigned char nvxnu_host_bridge_cfg[4096];
int nvxnu_host_has_bridge;
unsigned long long nvxnu_host_used_base[4], nvxnu_host_used_size[4];
unsigned long long nvxnu_host_bar1_base;
void *nvxnu_kpi_pci_upstream_bridge(void *os_device) { (void)os_device; return nvxnu_host_has_bridge ? nvxnu_host_bridge_cfg : NULL; }
int nvxnu_kpi_pci_mem_in_use(void *os_device, unsigned long long base, unsigned long long size)
{
    int i, n = 0;
    (void)os_device;
    for (i = 0; i < 4; i++)
        if (nvxnu_host_used_size[i] && nvxnu_host_used_base[i] < base + size && base < nvxnu_host_used_base[i] + nvxnu_host_used_size[i])
            n++;
    return n;
}
unsigned long long nvxnu_kpi_k1_bar1_base(void) { return nvxnu_host_bar1_base; }
int nvxnu_host_pm = 0;
int nvxnu_kpi_pm_enabled(void) { return nvxnu_host_pm; }
void *nvxnu_kpi_pageable_alloc(unsigned long long size) { return size == 0 ? NULL : malloc((size_t)size); }
void nvxnu_kpi_pageable_free(void *p, unsigned long long size) { (void)size; free(p); }
/* the auto placement: off unless a test turns it on and hands a _CRS */
int nvxnu_host_bar1_auto;
unsigned char nvxnu_host_crs[256];
int nvxnu_host_crs_len = -1;
int nvxnu_kpi_k1_bar1_auto(void) { return nvxnu_host_bar1_auto; }
int nvxnu_kpi_host_crs(void *os_device, unsigned char *buf, unsigned int cap)
{
    (void)os_device;
    if (nvxnu_host_crs_len < 0 || (unsigned int)nvxnu_host_crs_len > cap)
        return -1;
    memcpy(buf, nvxnu_host_crs, (size_t)nvxnu_host_crs_len);
    return nvxnu_host_crs_len;
}
unsigned long long nvxnu_host_range_phys[6], nvxnu_host_range_size[6];
int nvxnu_kpi_pci_bar_range_set(void *os_device, unsigned int reg, unsigned long long phys, unsigned long long size)
{
    unsigned int i = (reg - 0x10u) / 4u;
    (void)os_device;
    if (reg < 0x10u || i >= 6 || size == 0)
        return -1;
    nvxnu_host_range_phys[i] = phys;
    nvxnu_host_range_size[i] = size;
    return 1;
}
unsigned int nvxnu_kpi_cpu_phys_bits(void) { return 48; }
int nvxnu_host_k1_flr;
int nvxnu_kpi_k1_flr_on_failure(void) { return nvxnu_host_k1_level >= 1 && nvxnu_host_k1_flr == 1; }

void nvxnu_kpi_crumb(const char *stage, long long value)
{
    snprintf(nvxnu_host_last_crumb, sizeof(nvxnu_host_last_crumb), "%s %lld", stage, value);
    nvxnu_host_crumbs++;
}

/* --- memory: host stand-ins. "Physical" is the host address (a fixture for the layer's bookkeeping, not RAM a device
 * could see); a mapping of pages is only possible when they are consecutive, which is what the tests use. ------- */
struct host_mem { void *p; unsigned long long size; };
int nvxnu_host_mem_live, nvxnu_host_maps_live, nvxnu_host_wired_live, nvxnu_host_dma_live;
int nvxnu_host_mem_last_contig, nvxnu_host_mem_last_cache;
unsigned long long nvxnu_host_mem_last_mask, nvxnu_host_mem_last_align;
int nvxnu_host_mem_fail_after = -1;  /* fail the Nth next allocation (0 = the next one) */
int nvxnu_host_mem_phys_calls;
/* Physically contiguous runs of this many pages, each 1 MiB further on than the last (0: the host address, one run). */
unsigned long long nvxnu_host_mem_run_pages;

void *nvxnu_kpi_mem_alloc(unsigned long long size, unsigned long long align, int contiguous,
                          unsigned long long phys_mask, int cache, void **kva)
{
    struct host_mem *m;
    if (nvxnu_host_mem_fail_after == 0) { nvxnu_host_mem_fail_after = -1; return NULL; }
    if (nvxnu_host_mem_fail_after > 0) nvxnu_host_mem_fail_after--;
    m = malloc(sizeof(*m));
    if (m == NULL) return NULL;
    if (align < 4096) align = 4096;
    if (posix_memalign(&m->p, align, size) != 0) { free(m); return NULL; }
    memset(m->p, 0, size);  /* the KPI hands out zeroed memory */
    m->size = size;
    nvxnu_host_mem_last_contig = contiguous; nvxnu_host_mem_last_cache = cache;
    nvxnu_host_mem_last_mask = phys_mask; nvxnu_host_mem_last_align = align;
    nvxnu_host_mem_live++;
    *kva = m->p;
    return m;
}
void nvxnu_kpi_mem_free(void *mem) { struct host_mem *m = mem; free(m->p); free(m); nvxnu_host_mem_live--; }
int nvxnu_kpi_mem_phys_run(void *mem, unsigned long long offset, unsigned long long *phys, unsigned long long *run)
{
    struct host_mem *m = mem;
    unsigned long long rp = nvxnu_host_mem_run_pages, page = offset / 4096, len = m->size - offset;
    if (offset >= m->size) return -1;
    nvxnu_host_mem_phys_calls++;
    *phys = (unsigned long long)(unsigned char *)m->p + offset;
    if (rp != 0) {
        *phys += (page / rp) << 20;
        if ((rp - page % rp) * 4096 - (offset & 4095) < len)
            len = (rp - page % rp) * 4096 - (offset & 4095);
    }
    *run = len;
    return 0;
}
int nvxnu_kpi_mem_phys(void *mem, unsigned long long offset, unsigned long long *phys)
{
    unsigned long long run;
    return nvxnu_kpi_mem_phys_run(mem, offset, phys, &run);
}

/* host: records the request (no second address space to map into); the handle is freed by nvxnu_kpi_unmap */
unsigned long long nvxnu_kpi_host_last_user_map[3];   /* addr, first phys, count */
int nvxnu_host_fail_user_map;                         /* tests: the task's map refuses */
void *nvxnu_kpi_map_user_pages_fixed(unsigned long long addr, const unsigned long long *phys, unsigned int count,
                                     int cache, void **map)
{
    (void)cache;
    if (addr == 0 || (addr & 4095) || count == 0 || nvxnu_host_fail_user_map) return NULL;
    nvxnu_kpi_host_last_user_map[0] = addr; nvxnu_kpi_host_last_user_map[1] = phys[0]; nvxnu_kpi_host_last_user_map[2] = count;
    *map = (void *)(uintptr_t)(addr | 1);
    nvxnu_host_maps_live++;
    return (void *)(uintptr_t)addr;
}

/* host: a table of the single pages "mapped" (address, physical, writable), for the tests to read */
#define HOST_UPAGES 64
static struct { unsigned long long addr, phys; int state; } host_upages[HOST_UPAGES];
int nvxnu_host_user_spaces_live, nvxnu_host_user_pages_live;
int nvxnu_kpi_host_user_page_state(unsigned long long addr, unsigned long long *phys)   /* 0 none, 1 read-only, 2 read/write */
{
    int i;
    for (i = 0; i < HOST_UPAGES; i++)
        if (host_upages[i].state && host_upages[i].addr == addr) { if (phys) *phys = host_upages[i].phys; return host_upages[i].state; }
    return 0;
}
void *nvxnu_kpi_user_space_get(void) { nvxnu_host_user_spaces_live++; return &nvxnu_host_user_spaces_live; }
void nvxnu_kpi_user_space_put(void *space) { if (space) nvxnu_host_user_spaces_live--; }
void *nvxnu_kpi_user_page_map(void *space, unsigned long long addr, unsigned long long phys, int writable)
{
    int i;
    if (space != &nvxnu_host_user_spaces_live || addr == 0 || (addr & 4095)) return NULL;
    for (i = 0; i < HOST_UPAGES; i++)
        if (!host_upages[i].state) {
            host_upages[i].addr = addr; host_upages[i].phys = phys; host_upages[i].state = writable ? 2 : 1;
            nvxnu_host_user_pages_live++;
            return &host_upages[i];
        }
    return NULL;
}
void nvxnu_kpi_user_page_unmap(void *space, unsigned long long addr, void *page)
{
    int i;
    (void)space;
    for (i = 0; i < HOST_UPAGES; i++)
        if (page == &host_upages[i] && host_upages[i].state && host_upages[i].addr == addr) { host_upages[i].state = 0; nvxnu_host_user_pages_live--; }
}

void *nvxnu_kpi_map_ram_pages(const unsigned long long *phys, unsigned int count, int cache, void **map)
{
    return nvxnu_kpi_map_pages(phys, count, cache, map);   /* the host has no lazy kernel mappings */
}

void *nvxnu_kpi_map_pages(const unsigned long long *phys, unsigned int count, int cache, void **map)
{
    unsigned int i;
    (void)cache;
    for (i = 1; i < count; i++)
        if (phys[i] != phys[0] + (unsigned long long)i * 4096) return NULL;
    *map = (void *)(phys[0] | 1);  /* any non-NULL handle */
    nvxnu_host_maps_live++;
    return (void *)phys[0];
}
void *nvxnu_kpi_map_range(unsigned long long phys, unsigned long long size, int cache, void **map)
{
    static unsigned char page0[4096];  /* physical 0 has no host address: a stand-in page */
    (void)size; (void)cache;
    *map = (void *)(phys | 1);
    nvxnu_host_maps_live++;
    return phys == 0 ? (void *)page0 : (void *)phys;
}
void nvxnu_kpi_unmap(void *map) { if (map) nvxnu_host_maps_live--; }

struct host_wired { unsigned long long uaddr, size; };
void *nvxnu_kpi_user_wire(unsigned long long uaddr, unsigned long long size, int write)
{
    struct host_wired *w;
    (void)write;
    if (uaddr == 0) return NULL;  /* NULL stands for an unmapped user address */
    w = malloc(sizeof(*w));
    if (w == NULL) return NULL;
    w->uaddr = uaddr; w->size = size;
    nvxnu_host_wired_live++;
    return w;
}
int nvxnu_kpi_user_page_phys(void *wired, unsigned long long index, unsigned long long *phys)
{
    struct host_wired *w = wired;
    if (index * 4096 >= w->size) return -1;
    *phys = (w->uaddr & ~4095ull) + index * 4096;
    return 0;
}
void nvxnu_kpi_user_unwire(void *wired) { free(wired); nvxnu_host_wired_live--; }

unsigned long long nvxnu_host_dma_offset;  /* bus = phys + offset: lets a test put pages outside the window */
void *nvxnu_kpi_dma_map(void *os_device, const unsigned long long *phys, unsigned long long count, int contiguous,
                        int read_only, unsigned long long *bus)
{
    unsigned long long i, n = contiguous ? 1 : count;
    (void)os_device; (void)read_only;
    for (i = 0; i < n; i++) bus[i] = phys[i] + nvxnu_host_dma_offset;
    nvxnu_host_dma_live++;
    return (void *)1;
}
void nvxnu_kpi_dma_unmap(void *dma) { if (dma) nvxnu_host_dma_live--; }
