/* SPDX-License-Identifier: GPL-3.0-only */
/* ukc: time (linux/jiffies.h, ktime.h, timekeeping.h, delay.h, timer.h). src/ukc_time.c.
 * jiffies count from nvxnu_kpi_uptime_ns at HZ = 1000; ktime_get and ktime_get_raw are the same monotonic uptime
 * (XNU has no NTP slew on mach_absolute_time). Timers are kept by ukc itself, as Linux's timer wheel: arming and
 * deleting work in any context and need no per-timer resource, and one ukc kernel thread runs the expired callbacks,
 * inside nvxnu_kpi_atomic_enter/exit, as Linux runs them in softirq context. */
#ifndef UKC_TIME_H
#define UKC_TIME_H

#define HZ              1000
#define USER_HZ         100
#define MSEC_PER_SEC    1000L
#define USEC_PER_MSEC   1000L
#define NSEC_PER_USEC   1000L
#define NSEC_PER_MSEC   1000000L
#define USEC_PER_SEC    1000000L
#define NSEC_PER_SEC    1000000000L
#define MAX_JIFFY_OFFSET ((LONG_MAX >> 1) - 1)

unsigned long ukc_jiffies(void);
#define jiffies ukc_jiffies()
static inline u64 get_jiffies_64(void) { return ukc_jiffies(); }
#define time_after(a, b)      ((long)((b) - (a)) < 0)
#define time_before(a, b)     time_after(b, a)
#define time_after_eq(a, b)   ((long)((a) - (b)) >= 0)
#define time_before_eq(a, b)  time_after_eq(b, a)
#define time_is_after_jiffies(a)  time_before(jiffies, a)
#define time_is_before_jiffies(a) time_after(jiffies, a)
static inline unsigned long msecs_to_jiffies(unsigned int m) { return (unsigned long)m * HZ / MSEC_PER_SEC; }
static inline unsigned long __usecs_to_jiffies(unsigned int u) { return DIV_ROUND_UP((unsigned long)u * HZ, USEC_PER_SEC); }
#define usecs_to_jiffies(u) __usecs_to_jiffies(u)
static inline unsigned long nsecs_to_jiffies(u64 n) { return (unsigned long)DIV_ROUND_UP(n, NSEC_PER_SEC / HZ); }
static inline unsigned int jiffies_to_msecs(unsigned long j) { return (unsigned int)(j * (MSEC_PER_SEC / HZ)); }
static inline unsigned int jiffies_to_usecs(unsigned long j) { return (unsigned int)(j * (USEC_PER_SEC / HZ)); }
static inline u64 jiffies_to_nsecs(unsigned long j) { return (u64)j * (NSEC_PER_SEC / HZ); }

#define KTIME_MAX ((s64)~((u64)1 << 63))
u64 ukc_ktime_ns(void);
static inline ktime_t ktime_get(void)          { return (ktime_t)ukc_ktime_ns(); }
static inline ktime_t ktime_get_raw(void)      { return (ktime_t)ukc_ktime_ns(); }
static inline u64 ktime_get_ns(void)           { return ukc_ktime_ns(); }
static inline u64 ktime_get_raw_ns(void)       { return ukc_ktime_ns(); }
static inline u64 ktime_get_mono_fast_ns(void) { return ukc_ktime_ns(); }
static inline u64 ktime_get_boottime_ns(void)  { return ukc_ktime_ns(); }
void ukc_ktime_get_real_ts64(struct timespec64 *ts);
#define ktime_get_real_ts64(ts) ukc_ktime_get_real_ts64(ts)
static inline void ktime_get_raw_ts64(struct timespec64 *ts)
{ u64 n = ukc_ktime_ns(); ts->tv_sec = (time64_t)(n / NSEC_PER_SEC); ts->tv_nsec = (long)(n % NSEC_PER_SEC); }
static inline void ktime_get_ts64(struct timespec64 *ts) { ktime_get_raw_ts64(ts); }
static inline time64_t ktime_get_seconds(void) { return (time64_t)(ukc_ktime_ns() / NSEC_PER_SEC); }
static inline time64_t ktime_get_real_seconds(void) { struct timespec64 t; ukc_ktime_get_real_ts64(&t); return t.tv_sec; }
static inline s64 ktime_to_ns(ktime_t t)  { return t; }
static inline s64 ktime_to_us(ktime_t t)  { return t / NSEC_PER_USEC; }
static inline s64 ktime_to_ms(ktime_t t)  { return t / NSEC_PER_MSEC; }
static inline ktime_t ns_to_ktime(u64 n)  { return (ktime_t)n; }
static inline ktime_t ms_to_ktime(u64 m)  { return (ktime_t)(m * NSEC_PER_MSEC); }
#define ktime_sub(a, b)        ((a) - (b))
#define ktime_add(a, b)        ((a) + (b))
#define ktime_add_ns(t, n)     ((t) + (s64)(n))
#define ktime_add_us(t, u)     ((t) + (s64)(u) * NSEC_PER_USEC)
#define ktime_add_ms(t, m)     ((t) + (s64)(m) * NSEC_PER_MSEC)
#define ktime_compare(a, b)    ((a) < (b) ? -1 : (a) > (b) ? 1 : 0)
#define ktime_after(a, b)      ((a) > (b))
#define ktime_before(a, b)     ((a) < (b))
#define ktime_us_delta(a, b)   ktime_to_us(ktime_sub(a, b))
#define ktime_ms_delta(a, b)   ktime_to_ms(ktime_sub(a, b))
static inline struct timespec64 ns_to_timespec64(s64 n)
{ struct timespec64 t = { (time64_t)(n / NSEC_PER_SEC), (long)(n % NSEC_PER_SEC) }; return t; }
static inline s64 timespec64_to_ns(const struct timespec64 *t) { return t->tv_sec * NSEC_PER_SEC + t->tv_nsec; }

/* delays: udelay/ndelay/mdelay busy-wait (valid with interrupts off); msleep and usleep_range sleep (thread only) */
void __udelay(unsigned long usecs);
void __ndelay(unsigned long nsecs);
#define udelay(n)  __udelay(n)
#define ndelay(n)  __ndelay(n)
#define mdelay(n)  do { unsigned long __m = (n); while (__m--) udelay(1000); } while (0)
/* ukc_ names: XNU's BSD KPI exports its own msleep (D-K23) */
void ukc_msleep(unsigned int msecs);
unsigned long ukc_msleep_interruptible(unsigned int msecs);
#define msleep ukc_msleep
#define msleep_interruptible ukc_msleep_interruptible
void usleep_range_state(unsigned long min, unsigned long max, unsigned int state);
#define usleep_range(min, max) usleep_range_state(min, max, TASK_UNINTERRUPTIBLE)
#define fsleep(us) usleep_range(us, (us) + (us) / 4)
static inline void ssleep(unsigned int s) { msleep(s * 1000); }

/* timers */
struct timer_list {
    struct hlist_node entry;
    unsigned long     expires;
    void            (*function)(struct timer_list *t);
    unsigned int      flags;
};
#define TIMER_DEFERRABLE 0x00080000
#define TIMER_IRQSAFE    0x00200000
void init_timer_key(struct timer_list *t, void (*fn)(struct timer_list *), unsigned int flags, const char *name,
                    struct lock_class_key *key);
#define timer_setup(t, fn, flags) init_timer_key((t), (fn), (flags), NULL, NULL)
int  mod_timer(struct timer_list *t, unsigned long expires);
void add_timer(struct timer_list *t);
int  timer_delete(struct timer_list *t);
int  timer_delete_sync(struct timer_list *t);
#define del_timer(t)      timer_delete(t)
#define del_timer_sync(t) timer_delete_sync(t)
static inline int timer_pending(const struct timer_list *t) { return READ_ONCE(t->entry.pprev) != NULL; }
#define from_timer(var, callback_timer, timer_fieldname) container_of(callback_timer, __typeof__(*var), timer_fieldname)
#define timer_container_of from_timer

#endif
