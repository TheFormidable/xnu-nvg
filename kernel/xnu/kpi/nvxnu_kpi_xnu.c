/*
 * XNU layer for NVIDIA's RM (K0e), D-K17: the XNU side of nvxnu_kpi.h. Includes Kernel.framework only, never an
 * NVIDIA header. Compiles only on the Mac with the SDK:
 *   xcrun clang -arch x86_64 -mkernel -mmacosx-version-min=13.0 -I kernel/xnu/include -Wall -Werror -c ...
 * Every call here is a KPI a third-party kext may use; anything with no such KPI says so (flush_cache_all).
 */
#include <mach/mach_types.h>
#include <kern/locks.h>
#include <kern/clock.h>
#include <kern/sched_prim.h>
#include <kern/thread.h>
#include <kern/thread_call.h>
#include <libkern/OSAtomic.h>
#include <libkern/OSDebug.h>
#include <libkern/version.h>
#include <libkern/crypto/rand.h>
#include <sys/systm.h>
#include <sys/sysctl.h>
#include <sys/kauth.h>
#include <sys/proc.h>
#include <sys/signal.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <libkern/OSKextLib.h>
#include <mach/vm_param.h>
#include <pexpert/pexpert.h>
#include <sys/vnode.h>
#include <sys/fcntl.h>
#include <sys/errno.h>
#include <sys/uio.h>
#include <libkern/crypto/sha1.h>
#include <stdarg.h>
#include "nvxnu_kpi.h"
#include "nvxnu_glue.h"

/* com.apple.kpi.libkern exports these (checked on the Mac in K0c); declared here in case no SDK header does. */
extern boolean_t ml_at_interrupt_context(void);
extern boolean_t ml_get_interrupts_enabled(void);
extern boolean_t ml_set_interrupts_enabled(boolean_t enable);
/* Exported but not declared by the SDK's public headers (checked on the Mac): cpu_number in com.apple.kpi.unsupported,
 * lck_spin_try_lock in com.apple.kpi.libkern. */
extern int cpu_number(void);
extern boolean_t lck_spin_try_lock(lck_spin_t *lck);

static lck_grp_t *nvxnu_grp(void)
{
    static lck_grp_t *grp;
    if (grp == NULL) {
        lck_grp_t *g = lck_grp_alloc_init("nvxnu", LCK_GRP_ATTR_NULL);
        if (!OSCompareAndSwapPtr(NULL, g, (void * volatile *)&grp))
            lck_grp_free(g);
    }
    return grp;
}

/* --- context ---------------------------------------------------------------------------------------------- */

int nvxnu_kpi_at_interrupt(void)         { return ml_at_interrupt_context() ? 1 : 0; }
int nvxnu_kpi_interrupts_enabled(void)   { return ml_get_interrupts_enabled() ? 1 : 0; }
int nvxnu_kpi_set_interrupts(int enable) { return ml_set_interrupts_enabled(enable ? TRUE : FALSE) ? 1 : 0; }

/* Threads currently inside rm_isr/rm_isr_bh (the workloop threads of D-K13), one slot per GPU at most. */
#define NVXNU_ISR_SLOTS 8
static thread_t volatile isr_thread[NVXNU_ISR_SLOTS];

int nvxnu_kpi_thread_in_isr(void)
{
    thread_t self = current_thread();
    int i;
    for (i = 0; i < NVXNU_ISR_SLOTS; i++)
        if (isr_thread[i] == self)
            return 1;
    return 0;
}

/* D-K38: the slot of the calling thread while it is inside rm_isr, -1 otherwise. */
int nvxnu_kpi_isr_slot(void)
{
    thread_t self = current_thread();
    int i;
    for (i = 0; i < NVXNU_ISR_SLOTS; i++)
        if (isr_thread[i] == self)
            return i;
    return -1;
}

void nvxnu_kpi_isr_enter(void)
{
    thread_t self = current_thread();
    int i;
    for (i = 0; i < NVXNU_ISR_SLOTS; i++)
        if (OSCompareAndSwapPtr(NULL, self, (void * volatile *)&isr_thread[i]))
            return;
    panic("nvxnu: more than %d threads inside rm_isr", NVXNU_ISR_SLOTS);
}

void nvxnu_kpi_isr_exit(void)
{
    thread_t self = current_thread();
    int i;
    for (i = 0; i < NVXNU_ISR_SLOTS; i++)
        if (OSCompareAndSwapPtr(self, NULL, (void * volatile *)&isr_thread[i]))
            return;
}

/* Threads inside a timer callback the RM must see as atomic (Linux runs them in softirq). */
#define NVXNU_ATOMIC_SLOTS 16
static thread_t volatile atomic_thread[NVXNU_ATOMIC_SLOTS];

int nvxnu_kpi_thread_in_atomic(void)
{
    thread_t self = current_thread();
    int i;
    for (i = 0; i < NVXNU_ATOMIC_SLOTS; i++)
        if (atomic_thread[i] == self)
            return 1;
    return 0;
}

void nvxnu_kpi_atomic_enter(void)
{
    thread_t self = current_thread();
    int i;
    for (i = 0; i < NVXNU_ATOMIC_SLOTS; i++)
        if (OSCompareAndSwapPtr(NULL, self, (void * volatile *)&atomic_thread[i]))
            return;
    panic("nvxnu: more than %d threads in atomic timer callbacks", NVXNU_ATOMIC_SLOTS);
}

void nvxnu_kpi_atomic_exit(void)
{
    thread_t self = current_thread();
    int i;
    for (i = 0; i < NVXNU_ATOMIC_SLOTS; i++)
        if (OSCompareAndSwapPtr(self, NULL, (void * volatile *)&atomic_thread[i]))
            return;
}

/* --- heap ------------------------------------------------------------------------------------------------- */

void *nvxnu_kpi_alloc(unsigned long long size)         { return IOMalloc((vm_size_t)size); }
void  nvxnu_kpi_free(void *p, unsigned long long size) { IOFree(p, (vm_size_t)size); }

/* --- spin locks ------------------------------------------------------------------------------------------- */

void *nvxnu_kpi_spin_alloc(void)    { return lck_spin_alloc_init(nvxnu_grp(), LCK_ATTR_NULL); }
void  nvxnu_kpi_spin_free(void *l)  { lck_spin_free(l, nvxnu_grp()); }
void  nvxnu_kpi_spin_lock(void *l)  { lck_spin_lock(l); }
int   nvxnu_kpi_spin_try(void *l)   { return lck_spin_try_lock(l) ? 1 : 0; }
void  nvxnu_kpi_spin_unlock(void *l){ lck_spin_unlock(l); }

int nvxnu_kpi_spin_sleep(void *l, const void *event, int interruptible)
{
    wait_result_t r = lck_spin_sleep(l, LCK_SLEEP_DEFAULT, (event_t)event,
                                     interruptible ? THREAD_ABORTSAFE : THREAD_UNINT);
    return r == THREAD_INTERRUPTED ? 1 : 0;
}

void nvxnu_kpi_wakeup(const void *event, int one)
{
    thread_wakeup_prim((event_t)event, one ? TRUE : FALSE, THREAD_AWAKENED);
}

#define NVXNU_MAX_WAIT_NS (86400ull * 1000000000ull)

int nvxnu_kpi_spin_sleep_timeout(void *l, const void *event, int interruptible, unsigned long long timeout_ns)
{
    uint64_t abs, deadline;
    wait_result_t r;

    if (timeout_ns > NVXNU_MAX_WAIT_NS)  /* a day: past that the conversions below would overflow */
        timeout_ns = NVXNU_MAX_WAIT_NS;
    nanoseconds_to_absolutetime(timeout_ns, &abs);
    clock_absolutetime_interval_to_deadline(abs, &deadline);
    r = lck_spin_sleep_deadline(l, LCK_SLEEP_DEFAULT, (event_t)event,
                                interruptible ? THREAD_ABORTSAFE : THREAD_UNINT, deadline);
    return r == THREAD_TIMED_OUT ? 2 : (r == THREAD_INTERRUPTED ? 1 : 0);
}

/* --- timers: thread_call, with the "wait for the running callback" done here, because thread_call_cancel_wait is
 * Apple-private (com.apple.kpi.private only, checked on the Mac). A cancel blocks re-arming until the running
 * callback, if any, has returned, so a callback that re-arms itself cannot outlive the cancel. ----------------- */

struct nvxnu_timer {
    thread_call_t call;
    IOLock       *lock;
    int           running;     /* the callback is executing */
    int           cancelling;  /* a cancel is waiting: arming is refused */
    void (*fn)(void *);
    void *arg;
};

static void nvxnu_timer_trampoline(thread_call_param_t p0, thread_call_param_t p1)
{
    struct nvxnu_timer *t = p0;

    (void)p1;
    IOLockLock(t->lock);
    if (t->cancelling) {
        IOLockUnlock(t->lock);
        return;
    }
    t->running = 1;
    IOLockUnlock(t->lock);

    t->fn(t->arg);

    IOLockLock(t->lock);
    t->running = 0;
    IOLockWakeup(t->lock, &t->running, false);
    IOLockUnlock(t->lock);
}

void *nvxnu_kpi_timer_alloc(void (*fn)(void *arg), void *arg)
{
    struct nvxnu_timer *t = IOMalloc(sizeof(*t));
    if (t == NULL)
        return NULL;
    bzero(t, sizeof(*t));
    t->fn = fn;
    t->arg = arg;
    t->lock = IOLockAlloc();
    /* thread_call_allocate gives high priority; the _with_priority form is Apple-private (checked on the Mac). */
    t->call = thread_call_allocate(nvxnu_timer_trampoline, t);
    if (t->call == NULL || t->lock == NULL) {
        if (t->call != NULL)
            thread_call_free(t->call);
        if (t->lock != NULL)
            IOLockFree(t->lock);
        IOFree(t, sizeof(*t));
        return NULL;
    }
    return t;
}

void nvxnu_kpi_timer_arm(void *timer, unsigned long long delay_ns)
{
    struct nvxnu_timer *t = timer;
    uint64_t abs, deadline;

    nanoseconds_to_absolutetime(delay_ns, &abs);
    clock_absolutetime_interval_to_deadline(abs, &deadline);
    IOLockLock(t->lock);
    if (!t->cancelling)
        thread_call_enter_delayed(t->call, deadline);
    IOLockUnlock(t->lock);
}

void nvxnu_kpi_timer_cancel_wait(void *timer)
{
    struct nvxnu_timer *t = timer;

    IOLockLock(t->lock);
    t->cancelling = 1;
    IOLockUnlock(t->lock);
    thread_call_cancel(t->call);       /* a pending shot */
    IOLockLock(t->lock);
    while (t->running)
        IOLockSleep(t->lock, &t->running, THREAD_UNINT);
    IOLockUnlock(t->lock);
    thread_call_cancel(t->call);       /* a shot that started while cancelling: its trampoline returns at once */
    IOLockLock(t->lock);
    t->cancelling = 0;
    IOLockUnlock(t->lock);
}

void nvxnu_kpi_timer_free(void *timer)
{
    struct nvxnu_timer *t = timer;

    nvxnu_kpi_timer_cancel_wait(t);
    while (!thread_call_free(t->call))  /* FALSE while a trampoline is still on its way out */
        IOSleep(1);
    IOLockFree(t->lock);
    IOFree(t, sizeof(*t));
}

/* --- reader/writer locks ---------------------------------------------------------------------------------- */

void *nvxnu_kpi_rw_alloc(void)             { return lck_rw_alloc_init(nvxnu_grp(), LCK_ATTR_NULL); }
void  nvxnu_kpi_rw_free(void *l)           { lck_rw_free(l, nvxnu_grp()); }
void  nvxnu_kpi_rw_lock_shared(void *l)    { lck_rw_lock_shared(l); }
void  nvxnu_kpi_rw_lock_exclusive(void *l) { lck_rw_lock_exclusive(l); }
int   nvxnu_kpi_rw_try_shared(void *l)     { return lck_rw_try_lock(l, LCK_RW_TYPE_SHARED) ? 1 : 0; }
int   nvxnu_kpi_rw_try_exclusive(void *l)  { return lck_rw_try_lock(l, LCK_RW_TYPE_EXCLUSIVE) ? 1 : 0; }
void  nvxnu_kpi_rw_unlock_shared(void *l)  { lck_rw_unlock_shared(l); }
void  nvxnu_kpi_rw_unlock_exclusive(void *l){ lck_rw_unlock_exclusive(l); }

/* --- time ------------------------------------------------------------------------------------------------- */

unsigned long long nvxnu_kpi_uptime_ns(void)
{
    uint64_t ns;
    absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
    return ns;
}

unsigned long long nvxnu_kpi_uptime_resolution_ns(void)
{
    uint64_t ns;
    absolutetime_to_nanoseconds(1, &ns);
    return ns ? ns : 1;
}

void nvxnu_kpi_wall_time(unsigned long long *sec, unsigned int *usec)
{
    clock_sec_t s;
    clock_usec_t us;
    clock_get_calendar_microtime(&s, &us);
    *sec = (unsigned long long)s;
    *usec = (unsigned int)us;
}

void nvxnu_kpi_spin_delay_us(unsigned int us) { IODelay(us); }
void nvxnu_kpi_sleep_ms(unsigned int ms)      { IOSleep(ms); }

/* --- CPU -------------------------------------------------------------------------------------------------- */

unsigned int nvxnu_kpi_cpu_count(void)
{
    int n = 0;
    size_t len = sizeof(n);
    if (sysctlbyname("hw.logicalcpu_max", &n, &len, NULL, 0) != 0 || n <= 0)
        return 1;
    return (unsigned int)n;
}

unsigned int nvxnu_kpi_cpu_number(void) { return (unsigned int)cpu_number(); }

/* No KPI lets a third-party kext run WBINVD on every CPU. The NVIDIA side turns this into NV_ERR_NOT_SUPPORTED. */
int nvxnu_kpi_flush_cache_all(void) { return -1; }

/* machdep.tsc.frequency answers user space but gives 0 to a kext's sysctlbyname (K1 boot, 2026-12-04: CPU_INFO said
 * 0 MHz). So it is measured once, as Linux does without cpufreq (rdtsc around mdelay(250), a busy wait), against
 * mach_absolute_time over a 50 ms busy wait (IODelay never sleeps, so any context the RM calls it from is fine), and
 * kept. */
static volatile uint64_t tsc_hz;

unsigned long long nvxnu_kpi_tsc_frequency_hz(void)
{
    uint64_t hz = 0, t0, t1, a0, a1, ns;
    size_t len = sizeof(hz);

    if (tsc_hz != 0)
        return tsc_hz;
    if (sysctlbyname("machdep.tsc.frequency", &hz, &len, NULL, 0) == 0 && hz != 0) {
        tsc_hz = hz;
        return hz;
    }
    a0 = mach_absolute_time();
    t0 = __builtin_ia32_rdtsc();
    IODelay(50000);
    t1 = __builtin_ia32_rdtsc();
    a1 = mach_absolute_time();
    absolutetime_to_nanoseconds(a1 - a0, &ns);
    if (ns == 0 || t1 <= t0)
        return 0;
    hz = (t1 - t0) / ns * 1000000000ull + (t1 - t0) % ns * 1000000000ull / ns;
    tsc_hz = hz;
    return hz;
}

/* --- logging ---------------------------------------------------------------------------------------------- */

int nvxnu_kpi_vsnprintf(char *buf, unsigned long size, const char *fmt, __builtin_va_list ap)
{
    return vsnprintf(buf, (size_t)size, fmt, ap);
}

/* K-UVM §10: the layer's ring keeps a copy for ioreg (the GPU service's xnvg-log), whatever the unified log shows. */
void nvxnu_kpi_log(const char *text)
{
    nvxnu_log_ring_put(text);
    IOLog("%s", text);
}
void nvxnu_kpi_backtrace(const char *why)  { OSReportWithBacktrace("%s", why); }
void nvxnu_kpi_panic(const char *why)      { panic("%s", why); }

/* --- process and security --------------------------------------------------------------------------------- */

/* uid 0: kauth_cred_issuser is only in the private and unsupported KPIs. */
int nvxnu_kpi_is_superuser(void)         { return kauth_cred_getuid(kauth_cred_get()) == 0 ? 1 : 0; }
unsigned int nvxnu_kpi_current_pid(void) { return (unsigned int)proc_selfpid(); }

int nvxnu_kpi_random(void *buf, unsigned int size)
{
    return random_buf(buf, size) == 0 ? 0 : -1;
}

void nvxnu_kpi_os_version(unsigned int *major, unsigned int *minor, unsigned int *build)
{
    *major = (unsigned int)version_major;
    *minor = (unsigned int)version_minor;
    *build = (unsigned int)version_revision;
}

unsigned int nvxnu_kpi_euid(void) { return (unsigned int)kauth_cred_getuid(kauth_cred_get()); }

unsigned long long nvxnu_kpi_ram_bytes(void)
{
    uint64_t m = 0;
    size_t l = sizeof(m);
    return sysctlbyname("hw.memsize", &m, &l, NULL, 0) == 0 ? (unsigned long long)m : 0;
}

unsigned int nvxnu_kpi_process_flags(void)
{
    unsigned int f = 0;
    proc_t p = proc_self();
    if (p == NULL)
        return NVXNU_PROC_KERNEL;
    if (proc_exiting(p))
        f |= NVXNU_PROC_EXITING;
    if (proc_pid(p) == 0)
        f |= NVXNU_PROC_KERNEL;
    proc_rele(p);
    return f;
}

void nvxnu_kpi_process_name(char *buf, unsigned int len)
{
    if (len == 0)
        return;
    buf[0] = '\0';
    proc_selfname(buf, (int)len);
    buf[len - 1] = '\0';
}

void *nvxnu_kpi_proc_ref(void)              { return proc_self(); }
void  nvxnu_kpi_proc_rele(void *proc)       { proc_rele((proc_t)proc); }
unsigned int nvxnu_kpi_proc_pid(void *proc) { return (unsigned int)proc_pid((proc_t)proc); }

/* --- user memory ------------------------------------------------------------------------------------------- */

int nvxnu_kpi_copyin(const void *user_src, void *kernel_dst, unsigned long long n)
{
    return copyin((user_addr_t)(uintptr_t)user_src, kernel_dst, (size_t)n) == 0 ? 0 : -1;
}

int nvxnu_kpi_copyout(const void *kernel_src, void *user_dst, unsigned long long n)
{
    return copyout(kernel_src, (user_addr_t)(uintptr_t)user_dst, (size_t)n) == 0 ? 0 : -1;
}

unsigned long long nvxnu_kpi_max_user_va(void) { return (unsigned long long)MACH_VM_MAX_ADDRESS; }

/* --- configuration ----------------------------------------------------------------------------------------- */

int nvxnu_kpi_boot_arg(const char *name, char *buf, unsigned int size)
{
    if (size == 0)
        return 0;
    buf[0] = '\0';
    return PE_parse_boot_argn(name, buf, (int)size) ? 1 : 0;
}

int nvxnu_kpi_boot_int(const char *name, int dflt)
{
    int v = dflt;

    return PE_parse_boot_argn(name, &v, sizeof(v)) ? v : dflt;
}

/* --- kernel threads: a kernel_thread_start thread that terminates itself when fn returns ---------------------- */

struct nvxnu_thread_start { void (*fn)(void *); void *arg; };

static void nvxnu_thread_main(void *p, wait_result_t wr)
{
    struct nvxnu_thread_start t = *(struct nvxnu_thread_start *)p;

    (void)wr;
    IOFree(p, sizeof(t));
    t.fn(t.arg);
    thread_terminate(current_thread());
}

int nvxnu_kpi_thread_start(void (*fn)(void *arg), void *arg)
{
    struct nvxnu_thread_start *t = IOMalloc(sizeof(*t));
    thread_t th;

    if (t == NULL)
        return -1;
    t->fn = fn;
    t->arg = arg;
    if (kernel_thread_start(nvxnu_thread_main, t, &th) != KERN_SUCCESS) {
        IOFree(t, sizeof(*t));
        return -1;
    }
    thread_deallocate(th);  /* kernel_thread_start returns a reference; the thread keeps running */
    return 0;
}

unsigned long long nvxnu_kpi_thread_id(void) { return (unsigned long long)thread_tid(current_thread()); }

/* --- platform: the kernel's version banner ("Darwin Kernel Version ...") ------------------------------------- */
const char *nvxnu_kpi_os_version_string(void) { return version; }

/* --- files on disk (K1, D-K20): the RM's firmware. A kext that OpenCore injects has no bundle on disk, so the kext
 * daemon cannot hand it resources (OSKextRequestResource, K0e); the files are read from the disk instead, as Linux's
 * request_firmware reads its directory. The read runs on a kernel thread of its own: the kernel's credentials, not
 * those of the process whose open started the GPU, so its sandbox cannot refuse it. The caller waits with a limit;
 * the request is shared by both sides and the last one to let go frees it, so a late reader never writes into freed
 * memory. ------------------------------------------------------------------------------------------------- */

#define NVXNU_FILE_TIMEOUT_S 120
#define NVXNU_FILE_CHUNK     (1u << 20)

struct nvxnu_file {
    void        *data;
    unsigned int size;
};

struct nvxnu_file_req {
    IOLock            *lock;
    volatile SInt32    refs;    /* the waiter and the reader */
    int                done;
    int                err;
    char               path[256];
    unsigned long long max;
    void              *data;
    unsigned int       size;
};

static void nvxnu_file_req_put(struct nvxnu_file_req *r)
{
    if (OSDecrementAtomic(&r->refs) != 1)
        return;
    if (r->data != NULL)  /* the waiter gave up before the bytes arrived */
        IOFree(r->data, r->size);
    IOLockFree(r->lock);
    IOFree(r, sizeof(*r));
}

static int nvxnu_file_read_now(const char *path, unsigned long long max, void **out, unsigned int *out_size)
{
    vfs_context_t ctx = vfs_context_create(NULL);
    vnode_t vp = NULLVP;
    struct vnode_attr va;
    unsigned long long size, off = 0;
    void *buf = NULL;
    int err;

    if (ctx == NULL)
        return ENOMEM;
    err = vnode_open(path, FREAD | O_NOFOLLOW, 0, 0, &vp, ctx);
    if (err != 0)
        goto out;
    if (!vnode_isreg(vp)) {
        err = EINVAL;
        goto close;
    }
    VATTR_INIT(&va);
    VATTR_WANTED(&va, va_data_size);
    err = vnode_getattr(vp, &va, ctx);
    if (err != 0)
        goto close;
    size = va.va_data_size;
    if (max == 0) {  /* nvxnu_kpi_file_stat: the size only, nothing read */
        *out_size = size > 0xffffffffull ? 0xffffffffu : (unsigned int)size;
        goto close;
    }
    if (size == 0 || size > max || size > 0x7fffffffull) {
        err = size == 0 ? EINVAL : EFBIG;
        goto close;
    }
    buf = IOMalloc((vm_size_t)size);
    if (buf == NULL) {
        err = ENOMEM;
        goto close;
    }
    while (off < size) {
        int chunk = (int)((size - off) < NVXNU_FILE_CHUNK ? (size - off) : NVXNU_FILE_CHUNK);
        int resid = 0;

        err = vn_rdwr(UIO_READ, vp, (caddr_t)buf + off, chunk, (off_t)off, UIO_SYSSPACE, 0, vfs_context_ucred(ctx),
                      &resid, vfs_context_proc(ctx));
        if (err == 0 && resid == chunk)
            err = EIO;  /* the file is shorter than its size said */
        if (err != 0)
            break;
        off += (unsigned long long)(chunk - resid);
    }
    if (err == 0) {
        *out = buf;
        *out_size = (unsigned int)size;
        buf = NULL;
    }
close:
    vnode_close(vp, FREAD, ctx);
out:
    if (buf != NULL)
        IOFree(buf, (vm_size_t)size);
    vfs_context_rele(ctx);
    return err;
}

static void nvxnu_file_reader(void *p)
{
    struct nvxnu_file_req *r = p;
    void *data = NULL;
    unsigned int size = 0;
    int err = nvxnu_file_read_now(r->path, r->max, &data, &size);

    IOLockLock(r->lock);
    r->err = err;
    r->data = data;
    r->size = size;
    r->done = 1;
    IOLockWakeup(r->lock, r, false);
    IOLockUnlock(r->lock);
    nvxnu_file_req_put(r);
}

int nvxnu_kpi_file_read(const char *path, unsigned long long max, const void **data, unsigned int *size, void **handle)
{
    struct nvxnu_file_req *r;
    struct nvxnu_file *f;
    uint64_t deadline;
    int err;

    if (strlen(path) >= sizeof(r->path))
        return ENAMETOOLONG;
    r = IOMalloc(sizeof(*r));
    if (r == NULL)
        return ENOMEM;
    bzero(r, sizeof(*r));
    r->lock = IOLockAlloc();
    if (r->lock == NULL) {
        IOFree(r, sizeof(*r));
        return ENOMEM;
    }
    strlcpy(r->path, path, sizeof(r->path));
    r->max = max;
    r->refs = 2;
    if (nvxnu_kpi_thread_start(nvxnu_file_reader, r) != 0) {
        r->refs = 1;
        nvxnu_file_req_put(r);
        return ENOMEM;
    }
    clock_interval_to_deadline(NVXNU_FILE_TIMEOUT_S, NSEC_PER_SEC, &deadline);
    IOLockLock(r->lock);
    while (!r->done)
        if (IOLockSleepDeadline(r->lock, r, deadline, THREAD_UNINT) == THREAD_TIMED_OUT)
            break;
    if (!r->done) {
        IOLockUnlock(r->lock);
        nvxnu_file_req_put(r);  /* the reader frees what it read */
        return ETIMEDOUT;
    }
    err = r->err;
    f = err == 0 ? IOMalloc(sizeof(*f)) : NULL;
    if (f != NULL) {
        f->data = r->data;
        f->size = r->size;
        r->data = NULL;
    } else if (err == 0) {
        err = ENOMEM;
    }
    IOLockUnlock(r->lock);
    nvxnu_file_req_put(r);
    if (err != 0)
        return err;
    *data = f->data;
    *size = f->size;
    *handle = f;
    return 0;
}

#define NVXNU_BOOT_WINDOW_S 300

int nvxnu_kpi_booting(void)
{
    return nvxnu_kpi_uptime_ns() < NVXNU_BOOT_WINDOW_S * 1000000000ull;
}

int nvxnu_kpi_file_stat(const char *path, unsigned int *size)
{
    struct nvxnu_file_req *r;
    uint64_t deadline;
    int err;

    if (strlen(path) >= sizeof(r->path))
        return ENAMETOOLONG;
    r = IOMalloc(sizeof(*r));
    if (r == NULL)
        return ENOMEM;
    bzero(r, sizeof(*r));
    r->lock = IOLockAlloc();
    if (r->lock == NULL) {
        IOFree(r, sizeof(*r));
        return ENOMEM;
    }
    strlcpy(r->path, path, sizeof(r->path));
    r->max = 0;  /* stat only: the reader sets size and leaves data NULL */
    r->refs = 2;
    if (nvxnu_kpi_thread_start(nvxnu_file_reader, r) != 0) {
        r->refs = 1;
        nvxnu_file_req_put(r);
        return ENOMEM;
    }
    clock_interval_to_deadline(NVXNU_FILE_TIMEOUT_S, NSEC_PER_SEC, &deadline);
    IOLockLock(r->lock);
    while (!r->done)
        if (IOLockSleepDeadline(r->lock, r, deadline, THREAD_UNINT) == THREAD_TIMED_OUT)
            break;
    err = r->done ? r->err : ETIMEDOUT;
    if (err == 0 && size != NULL)
        *size = r->size;
    IOLockUnlock(r->lock);
    nvxnu_file_req_put(r);
    return err;
}

void nvxnu_kpi_file_release(void *handle)
{
    struct nvxnu_file *f = handle;

    IOFree(f->data, f->size);
    IOFree(f, sizeof(*f));
}

void nvxnu_kpi_sha1(const void *data, unsigned int size, unsigned char digest[20])
{
    SHA1_CTX c;

    SHA1Init(&c);
    SHA1Update(&c, data, size);
    SHA1Final(digest, &c);
}

int nvxnu_kpi_k1_flr_on_failure(void)
{
    int on = 0;

    return nvxnu_kpi_k1_level() >= 1 && PE_parse_boot_argn("xnvgflr", &on, sizeof(on)) && on == 1;
}

/* D-K32: xnvgbar1=<base>; PE_parse_boot_argn reads 0x-prefixed numbers into the 8 bytes given. */
unsigned long long nvxnu_kpi_k1_bar1_base(void)
{
    unsigned long long base = 0;

    if (nvxnu_kpi_k1_level() < 1 || !PE_parse_boot_argn("xnvgbar1", &base, sizeof(base)))
        return 0;
    return base;
}

int nvxnu_kpi_pm_enabled(void)
{
    int on = 1;

    /* On by default since the K1 of 13-dic validated a sleep/wake cycle (#266); xnvgpm=0 turns it off */
    if (nvxnu_kpi_k1_level() < 1)
        return 0;
    PE_parse_boot_argn("xnvgpm", &on, sizeof(on));
    return on != 0;
}

/* No xnvgbar1 at all on a K1 boot: the place comes from the host bridge's _CRS (nvxnu_bar1_auto.h). */
int nvxnu_kpi_k1_bar1_auto(void)
{
    unsigned long long base = 0;

    return nvxnu_kpi_k1_level() >= 1 && !PE_parse_boot_argn("xnvgbar1", &base, sizeof(base));
}

unsigned int nvxnu_kpi_cpu_phys_bits(void)
{
    unsigned int a = 0x80000000u, b, c, d;

    __asm__ volatile("cpuid" : "+a"(a), "=b"(b), "=c"(c), "=d"(d));
    if (a < 0x80000008u)
        return 0;
    a = 0x80000008u;
    __asm__ volatile("cpuid" : "+a"(a), "=b"(b), "=c"(c), "=d"(d));
    return a & 0xffu;
}

/* --- K1 (D-K21): xnvg=<level>; numeric, so PE_parse_boot_argn stores it as an int ------------------------- */
int nvxnu_kpi_k1_level(void)
{
    int level = 0;

    if (!PE_parse_boot_argn("xnvg", &level, sizeof(level)) || level < 0)
        return 0;
    return level;
}

/* --- NVGRM: page attribute table (nvxnu_pat.h) ---------------------------------------------------------------------- */
#include "nvxnu_pat.h"
extern int rdmsr_carefully(uint32_t msr, uint32_t *lo, uint32_t *hi);   /* i386/proc_reg.h; com.apple.kpi.unsupported */
extern void mp_rendezvous_no_intrs(void (*action_func)(void *), void *arg);   /* the same, declared again below */

static volatile int nvxnu_pat_changed;

/* One CPU's part: in no-fill cache mode, caches written back, TLB flushed, the table written, caches and TLB again, then
 * restored, with every other CPU inside the same rendezvous (the order of XNU's own mtrr_update_action: Intel SDM vol. 3A,
 * "Programming the PAT" and "MTRR Considerations in MP Systems"). */
static void nvxnu_pat_fix_cpu(void *arg)
{
    uint32_t lo = 0, hi = 0;
    (void)arg;
    if (rdmsr_carefully(NVXNU_PAT_MSR, &lo, &hi) != 0)
        return;
    {
        const uint64_t pat = (uint64_t)hi << 32 | lo;
        if (nvxnu_pat_fix_wanted(pat, 1)) {
            const uint64_t want = nvxnu_pat_with_wc6(pat);
            uintptr_t cr0, cr3, cr4;
            const uintptr_t cd = (uintptr_t)1 << 30, nw = (uintptr_t)1 << 29, pge = (uintptr_t)1 << 7;   /* CR0.CD, CR0.NW, CR4.PGE */

            __asm__ volatile("mov %%cr0, %0" : "=r"(cr0));
            __asm__ volatile("mov %%cr4, %0" : "=r"(cr4));
            __asm__ volatile("mov %0, %%cr0" : : "r"((cr0 | cd) & ~nw) : "memory");
            __asm__ volatile("wbinvd" : : : "memory");
            if (cr4 & pge) {
                __asm__ volatile("mov %0, %%cr4" : : "r"(cr4 & ~pge) : "memory");
            } else {
                __asm__ volatile("mov %%cr3, %0" : "=r"(cr3));
                __asm__ volatile("mov %0, %%cr3" : : "r"(cr3) : "memory");
            }
            __asm__ volatile("wrmsr" : : "c"(NVXNU_PAT_MSR), "a"((uint32_t)want), "d"((uint32_t)(want >> 32)) : "memory");
            __asm__ volatile("wbinvd" : : : "memory");
            __asm__ volatile("mov %%cr3, %0" : "=r"(cr3));
            __asm__ volatile("mov %0, %%cr3" : : "r"(cr3) : "memory");
            __asm__ volatile("mov %0, %%cr0" : : "r"(cr0) : "memory");
            if (cr4 & pge)
                __asm__ volatile("mov %0, %%cr4" : : "r"(cr4) : "memory");
            __sync_fetch_and_add(&nvxnu_pat_changed, 1);
        }
    }
}

int nvxnu_kpi_pat(unsigned long long *found, unsigned long long *now, int *changed)
{
    uint32_t lo = 0, hi = 0;
    int ok = rdmsr_carefully(NVXNU_PAT_MSR, &lo, &hi) == 0;
    int fix = 1;   /* on unless nvgpatwc=0: validated on the K1 of 12-12 (41/0 tests, micro 12/12, no crashes; upload 3.5 -> 6.3 GB/s) */

    *found = ok ? ((uint64_t)hi << 32 | lo) : 0;
    *now = *found;
    *changed = 0;
    (void)PE_parse_boot_argn("nvgpatwc", &fix, sizeof(fix));   /* absent: fix stays 1 */
    if (ok && nvxnu_pat_fix_wanted(*found, 1) && fix != 0) {
        nvxnu_pat_changed = 0;
        mp_rendezvous_no_intrs(nvxnu_pat_fix_cpu, NULL);
        *changed = nvxnu_pat_changed;
        ok = rdmsr_carefully(NVXNU_PAT_MSR, &lo, &hi) == 0;
        *now = ok ? ((uint64_t)hi << 32 | lo) : 0;
    }
    return ok;
}

/* --- K-UVM U2: what ukc needs beyond this KPI (kernel/uvm/ukc/src/ukc_internal.h; host stand-in
 * kernel/uvm/ukc/host/ukc_kpi_host.c). Defined here, with the KPI, because only this side sees Kernel.framework. ---- */

/* com.apple.kpi.unsupported on x86_64 (Unsupported.x86_64.exports): action on every CPU with interrupts disabled,
 * returning once all have run it. Not declared by the SDK's public headers. */
extern void mp_rendezvous_no_intrs(void (*action_func)(void *), void *arg);

/* Linux's signal_pending / fatal_signal_pending of current: a signal pending for the calling process and not blocked
 * (proc_issignal: proc_pendingsignals of the process, com.apple.kpi.bsd). A kernel thread belongs to kernproc (pid 0),
 * which never has one. Not vfs_context_current: kmutil resolves it from kpi.private as well as kpi.unsupported. */
int ukc_kpi_signal_pending(int fatal_only)
{
    sigset_t mask = fatal_only ? sigmask(SIGKILL) : (sigset_t)~0u;
    return proc_issignal(proc_selfpid(), mask) != 0 ? 1 : 0;
}

/* on_each_cpu(fn, arg, 1): thread context, interrupts enabled (ukc checks might_sleep before calling). */
void ukc_kpi_on_each_cpu(void (*fn)(void *arg), void *arg)
{
    mp_rendezvous_no_intrs(fn, arg);
}

/* yield / cond_resched: give the CPU to another runnable thread, without waiting for anything. */
void ukc_kpi_yield(void)
{
    (void)thread_block(THREAD_CONTINUE_NULL);
}

/* preempt_disable nesting: called with interrupts already off, so the thread stays on this CPU until they are back on
 * and the CPU's slot is the execution context's. Same layout as ukc's struct. */
struct ukc_preempt_slot { int depth; int saved_irq; };
/* IOKit.exports (com.apple.kpi.iokit); pexpert.h declares it only for the kernel itself. The text of the value
 * whatever it looks like, where PE_parse_boot_argn would store a number as an int. */
extern boolean_t PE_parse_boot_arg_str(const char *arg_string, char *arg_ptr, int strlen);

int ukc_kpi_boot_arg(const char *name, char *buf, unsigned int size)
{
    if (size == 0 || size > 4096)
        return 0;
    buf[0] = '\0';
    return PE_parse_boot_arg_str(name, buf, (int)size) ? 1 : 0;
}

#define UKC_KPI_MAX_CPUS 256
static struct ukc_preempt_slot ukc_preempt_slots[UKC_KPI_MAX_CPUS];

struct ukc_preempt_slot *ukc_kpi_preempt_slot(void)
{
    int cpu = cpu_number();

    if (cpu < 0 || cpu >= UKC_KPI_MAX_CPUS)
        panic("XnuNvgRM: ukc preempt slot for CPU %d (more than %d CPUs)", cpu, UKC_KPI_MAX_CPUS);
    return &ukc_preempt_slots[cpu];
}
