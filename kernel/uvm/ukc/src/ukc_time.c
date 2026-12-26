// SPDX-License-Identifier: GPL-3.0-only
// ukc: jiffies, ktime, delays and timers (ukc/time.h).
#include "ukc_internal.h"

u64 ukc_ktime_ns(void) { return nvxnu_kpi_uptime_ns(); }
unsigned long ukc_jiffies(void) { return (unsigned long)(nvxnu_kpi_uptime_ns() / (NSEC_PER_SEC / HZ)); }

void ukc_ktime_get_real_ts64(struct timespec64 *ts)
{
    unsigned long long sec;
    unsigned int usec;
    nvxnu_kpi_wall_time(&sec, &usec);
    ts->tv_sec = (time64_t)sec;
    ts->tv_nsec = (long)usec * NSEC_PER_USEC;
}

void __udelay(unsigned long usecs)
{
    while (usecs > 1000000) { nvxnu_kpi_spin_delay_us(1000000); usecs -= 1000000; }
    nvxnu_kpi_spin_delay_us((unsigned int)usecs);
}

void __ndelay(unsigned long nsecs) { __udelay(DIV_ROUND_UP(nsecs, 1000)); }

void ukc_msleep(unsigned int msecs)
{
    might_sleep();
    nvxnu_kpi_sleep_ms(msecs ? msecs : 1);
}

unsigned long ukc_msleep_interruptible(unsigned int msecs)
{
    u64 end = ukc_ktime_ns() + (u64)msecs * NSEC_PER_MSEC;
    while (ukc_ktime_ns() < end) {
        if (signal_pending(current)) return (unsigned long)DIV_ROUND_UP(end - ukc_ktime_ns(), NSEC_PER_MSEC);
        nvxnu_kpi_sleep_ms(1);
    }
    return 0;
}

void usleep_range_state(unsigned long min, unsigned long max, unsigned int state)
{
    u64 end = ukc_ktime_ns() + (u64)min * NSEC_PER_USEC;
    (void)max; (void)state;
    might_sleep();
    /* XNU's sleep granularity is a millisecond: sleep whole milliseconds, then spin the remainder */
    while (ukc_ktime_ns() + NSEC_PER_MSEC <= end) nvxnu_kpi_sleep_ms(1);
    while (ukc_ktime_ns() < end) cpu_relax();
}

/* ---- timers -------------------------------------------------------------------------------------------------
 * Pending timers sit on one list under g_timer_lock (a ukc spinlock: any context). The timer thread sleeps until the
 * earliest expiry or until an arm moves it earlier (g_timer_gen), then runs each expired callback with the lock
 * dropped, inside an atomic section. timer_delete_sync waits while the callback it deletes runs, as Linux's does. */
static DEFINE_SPINLOCK(g_timer_lock);
static HLIST_HEAD(g_timers);
static struct timer_list *g_timer_running;
static unsigned long g_timer_gen;
static DECLARE_WAIT_QUEUE_HEAD(g_timer_wq);        /* the timer thread waits here */
static DECLARE_WAIT_QUEUE_HEAD(g_timer_done_wq);   /* timer_delete_sync waits here */
static struct task_struct *g_timer_thread;

void init_timer_key(struct timer_list *t, void (*fn)(struct timer_list *), unsigned int flags, const char *name,
                    struct lock_class_key *key)
{
    (void)name; (void)key;
    INIT_HLIST_NODE(&t->entry);
    t->function = fn;
    t->flags = flags;
    t->expires = 0;
}

static int timer_arm(struct timer_list *t, unsigned long expires)
{
    unsigned long f;
    int was;
    spin_lock_irqsave(&g_timer_lock, f);
    was = !hlist_unhashed(&t->entry);
    if (!was) hlist_add_head(&t->entry, &g_timers);
    t->expires = expires;
    g_timer_gen++;
    spin_unlock_irqrestore(&g_timer_lock, f);
    wake_up(&g_timer_wq);
    return was;
}

int mod_timer(struct timer_list *t, unsigned long expires) { return timer_arm(t, expires); }
void add_timer(struct timer_list *t) { (void)timer_arm(t, t->expires); }

int timer_delete(struct timer_list *t)
{
    unsigned long f;
    int was;
    spin_lock_irqsave(&g_timer_lock, f);
    was = !hlist_unhashed(&t->entry);
    hlist_del_init(&t->entry);
    spin_unlock_irqrestore(&g_timer_lock, f);
    return was;
}

int timer_delete_sync(struct timer_list *t)
{
    int was;
    might_sleep();
    WARN_ON(current == g_timer_thread);   /* from its own callback it would wait for itself */
    was = timer_delete(t);
    wait_event(g_timer_done_wq, READ_ONCE(g_timer_running) != t);
    return was;
}

static int timer_thread(void *arg)
{
    (void)arg;
    while (!kthread_should_stop()) {
        struct timer_list *t, *due = NULL, *first = NULL;
        unsigned long f, now, seen;
        long wait = MAX_SCHEDULE_TIMEOUT;
        spin_lock_irqsave(&g_timer_lock, f);
        now = ukc_jiffies();
        hlist_for_each_entry(t, &g_timers, entry) {
            if (time_after_eq(now, t->expires)) { due = t; break; }
            if (!first || time_before(t->expires, first->expires)) first = t;
        }
        if (due) {
            hlist_del_init(&due->entry);
            g_timer_running = due;
            spin_unlock_irqrestore(&g_timer_lock, f);
            nvxnu_kpi_atomic_enter();
            due->function(due);
            nvxnu_kpi_atomic_exit();
            spin_lock_irqsave(&g_timer_lock, f);
            g_timer_running = NULL;
            spin_unlock_irqrestore(&g_timer_lock, f);
            wake_up_all(&g_timer_done_wq);
            continue;
        }
        if (first) wait = (long)(first->expires - now);
        seen = g_timer_gen;
        spin_unlock_irqrestore(&g_timer_lock, f);
        wait_event_timeout(g_timer_wq, READ_ONCE(g_timer_gen) != seen || kthread_should_stop(), wait);
    }
    return 0;
}

int ukc_time_init(void)
{
    g_timer_thread = kthread_run(timer_thread, NULL, "ukc-timers");
    if (IS_ERR(g_timer_thread)) { int r = (int)PTR_ERR(g_timer_thread); g_timer_thread = NULL; return r; }
    return 0;
}

void ukc_time_exit(void)
{
    unsigned long f;
    if (!g_timer_thread) return;
    kthread_stop(g_timer_thread);
    g_timer_thread = NULL;
    spin_lock_irqsave(&g_timer_lock, f);
    WARN(!hlist_empty(&g_timers), "ukc: timers still armed at exit\n");
    spin_unlock_irqrestore(&g_timer_lock, f);
}
