/* SPDX-License-Identifier: GPL-3.0-only */
/* ukc: tasks and the scheduler surface (linux/sched.h, sched/signal.h, sched/mm.h, sched/task.h, cred.h, preempt.h,
 * hardirq.h, irqflags.h). src/ukc_sched.c.
 *
 * Every XNU thread that runs ukc code gets a task_struct the first time it asks for 'current' (a table keyed by the
 * XNU thread id). The XnuNvgUVM user client binds the calling thread's task to the mm_struct of its process for the
 * duration of a call (ukc_task_enter_user/ukc_task_exit_user); kthreads made by kthread_create have mm == NULL and
 * PF_KTHREAD, as on Linux. schedule()/wake_up_process() follow Linux's state protocol: a task that set itself
 * TASK_(UN)INTERRUPTIBLE and called schedule() sleeps until someone sets it back to TASK_RUNNING. */
#ifndef UKC_SCHED_H
#define UKC_SCHED_H

#define TASK_RUNNING          0x0000
#define TASK_INTERRUPTIBLE    0x0001
#define TASK_UNINTERRUPTIBLE  0x0002
#define TASK_KILLABLE         (TASK_WAKEKILL | TASK_UNINTERRUPTIBLE)
#define TASK_WAKEKILL         0x0100
#define TASK_NORMAL           (TASK_INTERRUPTIBLE | TASK_UNINTERRUPTIBLE)
#define TASK_IDLE             (TASK_UNINTERRUPTIBLE | 0x0400)
#define TASK_COMM_LEN         16

#define PF_EXITING            0x00000004
#define PF_KTHREAD            0x00200000
#define PF_MEMALLOC           0x00000800
#define PF_NOFREEZE           0x00008000

#define MAX_SCHEDULE_TIMEOUT  LONG_MAX
#define THREAD_SIZE           (4 * 4096)      /* XNU x86_64 kernel stack */

typedef struct { uid_t val; } kuid_t;
typedef struct { gid_t val; } kgid_t;
#define KUIDT_INIT(v) ((kuid_t){ v })
#define GLOBAL_ROOT_UID KUIDT_INIT(0)
static inline bool uid_eq(kuid_t a, kuid_t b) { return a.val == b.val; }
static inline uid_t __kuid_val(kuid_t u) { return u.val; }
struct user_namespace;
extern struct user_namespace init_user_ns;
static inline uid_t from_kuid(struct user_namespace *ns, kuid_t u) { (void)ns; return u.val; }
static inline uid_t from_kuid_munged(struct user_namespace *ns, kuid_t u) { (void)ns; return u.val; }

struct cred {
    kuid_t uid, euid, suid, fsuid;
    kgid_t gid, egid, sgid, fsgid;
};

struct mm_struct;
struct ukc_kthread;
struct pid;

struct task_struct {
    volatile long         __state;
    unsigned int          flags;
    pid_t                 pid;           /* XNU thread id, truncated (only used in messages) */
    pid_t                 tgid;          /* XNU process id */
    char                  comm[TASK_COMM_LEN];
    struct mm_struct     *mm;
    struct mm_struct     *active_mm;
    void                 *stack;         /* NULL: XNU owns kernel stacks (never a vmalloc address) */
    const struct cred    *cred;
    const struct cred    *real_cred;
    /* ukc */
    struct cred           ukc_cred;
    unsigned long long    ukc_thread;    /* nvxnu_kpi_thread_id */
    struct ukc_kthread   *ukc_kthread;
    struct task_struct   *ukc_hash_next;
    void                 *ukc_proc;      /* the XNU proc while inside a user call */
    unsigned int          ukc_user_depth;
    atomic_t              ukc_usage;
};

struct task_struct *ukc_current(void);
#define current ukc_current()
#define get_current() ukc_current()

/* The XnuNvgUVM user client brackets each call: binds this thread's task to proc's mm (created on first use, one per
 * process, as Linux's mm_struct). 0 or -ENOMEM. */
int  ukc_task_enter_user(void *proc, unsigned int pid, unsigned int euid);
void ukc_task_exit_user(void);
/* Forget a thread's task (thread exit / end of a user call on a thread that will not come back). */
void ukc_task_release_current(void);

/* user instruction pointer of a task (tools events): XNU gives a kext no access to it, so 0 ("unknown") */
#define KSTK_EIP(t) ((unsigned long)0)
static inline pid_t task_pid_nr(struct task_struct *t)  { return t->pid; }
static inline pid_t task_tgid_nr(struct task_struct *t) { return t->tgid; }
static inline pid_t task_pid_vnr(struct task_struct *t) { return t->pid; }
static inline pid_t task_tgid_vnr(struct task_struct *t) { return t->tgid; }
pid_t __task_pid_nr_ns(struct task_struct *t, int type, void *ns);
void ukc_get_task_struct(struct task_struct *t);
void ukc_put_task_struct(struct task_struct *t);
#define get_task_struct ukc_get_task_struct
#define put_task_struct ukc_put_task_struct
static inline const char *get_task_comm(char *buf, struct task_struct *t)
{
    int i; for (i = 0; i < TASK_COMM_LEN - 1 && t->comm[i]; i++) buf[i] = t->comm[i]; buf[i] = 0; return buf;
}

#define current_cred()   (current->cred)
#define current_euid()   (current->cred->euid)
#define current_uid()    (current->cred->uid)
#define CAP_SYS_ADMIN    21
#define CAP_SYS_NICE     23
#define CAP_IPC_LOCK     14
bool ukc_capable(int cap);
#define capable ukc_capable

long ukc_get_state(void);
void ukc_set_state(long state);
#define __set_current_state(s) ukc_set_state(s)
#define set_current_state(s)   do { ukc_set_state(s); smp_mb(); } while (0)
#define get_current_state()    ukc_get_state()
void schedule(void);
long schedule_timeout(long timeout);
long schedule_timeout_interruptible(long timeout);
long schedule_timeout_uninterruptible(long timeout);
long schedule_timeout_killable(long timeout);
int  wake_up_process(struct task_struct *t);
int  wake_up_state(struct task_struct *t, unsigned int state);
void yield(void);
int  ukc_cond_resched(void);
#define cond_resched() ukc_cond_resched()

int ukc_signal_pending(struct task_struct *t);
int ukc_fatal_signal_pending(struct task_struct *t);
#define signal_pending(t)        ukc_signal_pending(t)
#define fatal_signal_pending(t)  ukc_fatal_signal_pending(t)
static inline int signal_pending_state(unsigned int state, struct task_struct *t)
{
    if (!(state & (TASK_INTERRUPTIBLE | TASK_WAKEKILL))) return 0;
    if (!signal_pending(t)) return 0;
    return (state & TASK_INTERRUPTIBLE) || fatal_signal_pending(t);
}

/* Context. On XNU a spinlock in ukc disables interrupts, so "atomic" is: interrupts off, in the ISR, or inside one
 * of the RM's atomic sections (nvxnu_kpi_thread_in_atomic). */
int  ukc_in_interrupt(void);
int  ukc_in_atomic(void);
int  ukc_irqs_disabled(void);
#define in_interrupt()   ukc_in_interrupt()
#define in_irq()         ukc_in_interrupt()
#define in_hardirq()     ukc_in_interrupt()
#define in_softirq()     0
#define in_task()        (!ukc_in_interrupt())
#define in_atomic()      ukc_in_atomic()
#define irqs_disabled()  ukc_irqs_disabled()
#define preemptible()    (!ukc_in_atomic())
void ukc_might_sleep(const char *file, int line);
#define might_sleep()    ukc_might_sleep(__FILE__, __LINE__)
#define might_sleep_if(c) do { if (c) might_sleep(); } while (0)
#define might_resched()  do { } while (0)
#define might_fault()    might_sleep()
/* preempt_disable: interrupts off on this CPU (XNU kexts have no preemption-only KPI). Nests. */
void ukc_preempt_disable(void);
void ukc_preempt_enable(void);
#define preempt_disable()            ukc_preempt_disable()
#define preempt_enable()             ukc_preempt_enable()
#define preempt_enable_no_resched()  ukc_preempt_enable()
#define migrate_disable()            ukc_preempt_disable()
#define migrate_enable()             ukc_preempt_enable()
unsigned long ukc_local_irq_save(void);
void ukc_local_irq_restore(unsigned long flags);
#define local_irq_save(f)    do { (f) = ukc_local_irq_save(); } while (0)
#define local_irq_restore(f) ukc_local_irq_restore(f)
#define local_irq_disable()  ((void)ukc_local_irq_save())
#define local_irq_enable()   ukc_local_irq_restore(1)
#define raw_local_irq_save   local_irq_save
#define raw_local_irq_restore local_irq_restore

#endif
