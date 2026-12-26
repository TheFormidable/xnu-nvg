// SPDX-License-Identifier: GPL-3.0-only
// ukc: tasks, current, schedule/wake_up_process, calling context, preemption (ukc/sched.h).
#include "ukc_internal.h"

struct user_namespace { int dummy; };
struct user_namespace init_user_ns;

#define TASK_HASH 256
static struct task_struct *g_tasks[TASK_HASH];
static DEFINE_SPINLOCK(g_task_lock);
/* 'current' of a thread ukc has never seen, asked from a context that cannot allocate (interrupts off, ISR): a shared
 * kernel task with no mm. Linux's current there is whatever task was interrupted; nvidia-uvm never reads its mm from
 * an ISR. */
static struct task_struct g_atomic_task = { .__state = TASK_RUNNING, .flags = PF_KTHREAD, .comm = "ukc-atomic" };

static unsigned int task_hash(unsigned long long tid) { return (unsigned int)((tid * GOLDEN_RATIO_64) >> 56) & (TASK_HASH - 1); }

static struct task_struct *task_lookup(unsigned long long tid)
{
    struct task_struct *t;
    for (t = g_tasks[task_hash(tid)]; t; t = t->ukc_hash_next)
        if (t->ukc_thread == tid) return t;
    return NULL;
}

static void task_init(struct task_struct *t, unsigned long long tid, unsigned int flags, const char *comm)
{
    memset(t, 0, sizeof(*t));
    t->__state = TASK_RUNNING;
    t->flags = flags;
    t->pid = (pid_t)(tid & 0x7fffffff);
    t->tgid = 0;
    t->ukc_thread = tid;
    t->cred = t->real_cred = &t->ukc_cred;
    atomic_set(&t->ukc_usage, 1);
    if (comm) strscpy(t->comm, comm, sizeof(t->comm));
}

/* Called by kthread_create's thread: register a task allocated by its creator for this thread. */
void ukc_task_register(struct task_struct *t)
{
    unsigned long f;
    t->ukc_thread = nvxnu_kpi_thread_id();
    t->pid = (pid_t)(t->ukc_thread & 0x7fffffff);
    spin_lock_irqsave(&g_task_lock, f);
    t->ukc_hash_next = g_tasks[task_hash(t->ukc_thread)];
    g_tasks[task_hash(t->ukc_thread)] = t;
    spin_unlock_irqrestore(&g_task_lock, f);
}

static void task_unhash(struct task_struct *t)
{
    struct task_struct **pp;
    unsigned long f;
    spin_lock_irqsave(&g_task_lock, f);
    for (pp = &g_tasks[task_hash(t->ukc_thread)]; *pp; pp = &(*pp)->ukc_hash_next)
        if (*pp == t) { *pp = t->ukc_hash_next; break; }
    spin_unlock_irqrestore(&g_task_lock, f);
}

void ukc_task_unregister(struct task_struct *t) { task_unhash(t); }

struct task_struct *ukc_current(void)
{
    unsigned long long tid = nvxnu_kpi_thread_id();
    struct task_struct *t, *n;
    unsigned long f;
    spin_lock_irqsave(&g_task_lock, f);
    t = task_lookup(tid);
    spin_unlock_irqrestore(&g_task_lock, f);
    if (t) return t;
    if (ukc_in_atomic()) return &g_atomic_task;
    /* first use on a kernel thread ukc did not create (NVGRM's workloop, a timer thread): a kernel task */
    n = nvxnu_kpi_alloc(sizeof(*n));
    if (!n) return &g_atomic_task;
    task_init(n, tid, PF_KTHREAD, "nvgrm-kthread");
    spin_lock_irqsave(&g_task_lock, f);
    t = task_lookup(tid);
    if (!t) {
        n->ukc_hash_next = g_tasks[task_hash(tid)];
        g_tasks[task_hash(tid)] = n;
        t = n; n = NULL;
    }
    spin_unlock_irqrestore(&g_task_lock, f);
    if (n) nvxnu_kpi_free(n, sizeof(*n));
    return t;
}

struct mm_struct *ukc_mm_get_for_proc(void *proc, unsigned int pid);   /* src/ukc_mm.c, mm_users + 1 */

int ukc_task_enter_user(void *proc, unsigned int pid, unsigned int euid)
{
    struct task_struct *t = current;
    if (t == &g_atomic_task) return -ENOMEM;
    if (t->ukc_user_depth++ == 0) {
        struct mm_struct *mm = ukc_mm_get_for_proc(proc, pid);
        if (!mm) { t->ukc_user_depth--; return -ENOMEM; }
        t->flags &= ~PF_KTHREAD;
        t->mm = t->active_mm = mm;
        t->tgid = (pid_t)pid;
        t->ukc_proc = proc;
        t->ukc_cred.uid = t->ukc_cred.euid = t->ukc_cred.suid = t->ukc_cred.fsuid = KUIDT_INIT(euid);
        nvxnu_kpi_process_name(t->comm, sizeof(t->comm));
    }
    return 0;
}

void ukc_task_exit_user(void)
{
    struct task_struct *t = current;
    struct mm_struct *mm;
    if (WARN_ON(t->ukc_user_depth == 0)) return;
    if (--t->ukc_user_depth) return;
    mm = t->mm;
    t->mm = t->active_mm = NULL;
    t->ukc_proc = NULL;
    if (mm) mmput(mm);
    ukc_task_release_current();
}

void ukc_task_release_current(void)
{
    struct task_struct *t;
    unsigned long f;
    spin_lock_irqsave(&g_task_lock, f);
    t = task_lookup(nvxnu_kpi_thread_id());
    spin_unlock_irqrestore(&g_task_lock, f);
    if (!t || t->ukc_kthread || t->ukc_user_depth) return;
    task_unhash(t);
    ukc_put_task_struct(t);
}

void ukc_get_task_struct(struct task_struct *t) { if (t != &g_atomic_task) atomic_inc(&t->ukc_usage); }
void ukc_put_task_struct(struct task_struct *t)
{
    if (t == &g_atomic_task) return;
    if (atomic_dec_and_test(&t->ukc_usage)) nvxnu_kpi_free(t, sizeof(*t));
}

pid_t __task_pid_nr_ns(struct task_struct *t, int type, void *ns)
{
    (void)ns;
    return type == 1 ? t->tgid : t->pid;   /* PIDTYPE_TGID = 1 */
}

bool ukc_capable(int cap)
{
    (void)cap;
    return nvxnu_kpi_is_superuser() != 0;
}

/* ---- state machine ---------------------------------------------------------------------------------------- */
long ukc_get_state(void) { return READ_ONCE(current->__state); }
void ukc_set_state(long state) { WRITE_ONCE(current->__state, state); }

int wake_up_state(struct task_struct *t, unsigned int state)
{
    void *b = ukc_park_lock(t);
    int woke = 0;
    if (t->__state & (long)state) {
        t->__state = TASK_RUNNING;
        ukc_park_wake(t, 0);
        woke = 1;
    }
    ukc_park_unlock(b);
    return woke;
}
int wake_up_process(struct task_struct *t) { return wake_up_state(t, TASK_NORMAL); }

static long schedule_common(u64 timeout_ns)
{
    struct task_struct *t = current;
    u64 deadline = timeout_ns ? ukc_ktime_ns() + timeout_ns : 0;
    void *b;
    might_sleep();
    b = ukc_park_lock(t);
    while (t->__state != TASK_RUNNING) {
        int interruptible = (t->__state & (TASK_INTERRUPTIBLE | TASK_WAKEKILL)) != 0;
        u64 left = 0;
        int r;
        if (deadline) {
            u64 now = ukc_ktime_ns();
            if (now >= deadline) break;
            left = deadline - now;
        }
        r = ukc_park_sleep(b, t, interruptible, left);
        if (r == 1) break;   /* signal: Linux's schedule returns with the task running */
    }
    t->__state = TASK_RUNNING;
    ukc_park_unlock(b);
    if (!deadline) return 0;
    {
        u64 now = ukc_ktime_ns();
        return now >= deadline ? 0 : (long)nsecs_to_jiffies(deadline - now);
    }
}

void schedule(void)
{
    if (current->__state == TASK_RUNNING) { ukc_kpi_yield(); return; }
    (void)schedule_common(0);
}

long schedule_timeout(long timeout)
{
    if (timeout == MAX_SCHEDULE_TIMEOUT) { schedule(); return MAX_SCHEDULE_TIMEOUT; }
    if (timeout < 0) { WARN_ON(1); __set_current_state(TASK_RUNNING); return 0; }
    if (current->__state == TASK_RUNNING) { ukc_kpi_yield(); return timeout; }
    return schedule_common(jiffies_to_nsecs((unsigned long)(timeout ? timeout : 1)));
}
long schedule_timeout_interruptible(long t) { __set_current_state(TASK_INTERRUPTIBLE); return schedule_timeout(t); }
long schedule_timeout_killable(long t) { __set_current_state(TASK_KILLABLE); return schedule_timeout(t); }
long schedule_timeout_uninterruptible(long t) { __set_current_state(TASK_UNINTERRUPTIBLE); return schedule_timeout(t); }
void yield(void) { ukc_kpi_yield(); }
int ukc_cond_resched(void) { if (!ukc_in_atomic()) ukc_kpi_yield(); return 0; }

int ukc_signal_pending(struct task_struct *t)
{
    if (t != current || (t->flags & PF_KTHREAD)) return 0;
    return ukc_kpi_signal_pending(0);
}
int ukc_fatal_signal_pending(struct task_struct *t)
{
    if (t != current || (t->flags & PF_KTHREAD)) return 0;
    return ukc_kpi_signal_pending(1);
}

/* ---- context --------------------------------------------------------------------------------------------- */
int ukc_in_interrupt(void) { return nvxnu_kpi_at_interrupt() || nvxnu_kpi_thread_in_isr(); }
int ukc_irqs_disabled(void) { return !nvxnu_kpi_interrupts_enabled(); }
int ukc_in_atomic(void)
{
    return ukc_in_interrupt() || ukc_irqs_disabled() || nvxnu_kpi_thread_in_atomic();
}

void ukc_might_sleep(const char *file, int line)
{
    static bool warned;
    if (ukc_in_atomic() && !warned) {
        warned = true;
        ukc_warn_fmt(file, line, "sleeping function called from atomic context");
    }
}

void ukc_preempt_disable(void)
{
    int prev = nvxnu_kpi_set_interrupts(0);
    struct ukc_preempt_slot *s = ukc_kpi_preempt_slot();
    if (s->depth++ == 0) s->saved_irq = prev;
}

void ukc_preempt_enable(void)
{
    struct ukc_preempt_slot *s = ukc_kpi_preempt_slot();
    if (WARN_ON_ONCE(s->depth <= 0)) return;
    if (--s->depth == 0) nvxnu_kpi_set_interrupts(s->saved_irq);
}

unsigned long ukc_local_irq_save(void) { return (unsigned long)nvxnu_kpi_set_interrupts(0); }
void ukc_local_irq_restore(unsigned long flags) { nvxnu_kpi_set_interrupts((int)flags); }

int ukc_sched_init(void) { return 0; }
void ukc_sched_exit(void)
{
    unsigned int i;
    for (i = 0; i < TASK_HASH; i++) {
        while (g_tasks[i]) {
            struct task_struct *t = g_tasks[i];
            g_tasks[i] = t->ukc_hash_next;
            if (!t->ukc_kthread) ukc_put_task_struct(t);
        }
    }
}
