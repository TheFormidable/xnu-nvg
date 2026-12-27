/* SPDX-License-Identifier: GPL-3.0-only */
/* ukc: printk, pr_*, ratelimit, WARN/BUG, panic, dump_stack (linux/printk.h, asm/bug.h, linux/ratelimit.h).
 * Output goes to nvxnu_kpi_log, one message per call; the KERN_<level> prefix is kept as Linux's "<n>" text so the
 * log shows the level. WARN prints and continues, BUG panics, as Linux. */
#ifndef UKC_PRINTK_H
#define UKC_PRINTK_H

#define KERN_SOH      "\001"
#define KERN_EMERG    KERN_SOH "0"
#define KERN_ALERT    KERN_SOH "1"
#define KERN_CRIT     KERN_SOH "2"
#define KERN_ERR      KERN_SOH "3"
#define KERN_WARNING  KERN_SOH "4"
#define KERN_NOTICE   KERN_SOH "5"
#define KERN_INFO     KERN_SOH "6"
#define KERN_DEBUG    KERN_SOH "7"
#define KERN_DEFAULT  ""
#define KERN_CONT     KERN_SOH "c"

int ukc_printk(const char *fmt, ...) __printf(1, 2);
int ukc_vprintk(const char *fmt, va_list ap);
#define printk  ukc_printk
#define vprintk ukc_vprintk
#define pr_fmt(fmt) fmt
#define pr_emerg(fmt, ...)   printk(KERN_EMERG pr_fmt(fmt), ##__VA_ARGS__)
#define pr_alert(fmt, ...)   printk(KERN_ALERT pr_fmt(fmt), ##__VA_ARGS__)
#define pr_crit(fmt, ...)    printk(KERN_CRIT pr_fmt(fmt), ##__VA_ARGS__)
#define pr_err(fmt, ...)     printk(KERN_ERR pr_fmt(fmt), ##__VA_ARGS__)
#define pr_warn(fmt, ...)    printk(KERN_WARNING pr_fmt(fmt), ##__VA_ARGS__)
#define pr_warning           pr_warn
#define pr_notice(fmt, ...)  printk(KERN_NOTICE pr_fmt(fmt), ##__VA_ARGS__)
#define pr_info(fmt, ...)    printk(KERN_INFO pr_fmt(fmt), ##__VA_ARGS__)
#define pr_cont(fmt, ...)    printk(KERN_CONT fmt, ##__VA_ARGS__)
#define pr_debug(fmt, ...)   do { if (0) printk(KERN_DEBUG pr_fmt(fmt), ##__VA_ARGS__); } while (0)
#define pr_devel             pr_debug
#define no_printk(fmt, ...)  ({ if (0) printk(fmt, ##__VA_ARGS__); 0; })

/* ratelimit: at most burst messages per interval jiffies */
struct ratelimit_state {
    int interval;
    int burst;
    int printed;
    int missed;
    unsigned long begin;
    int lock;          /* ukc: a tiny spin on the state, any context */
};
#define DEFAULT_RATELIMIT_INTERVAL (5 * HZ)
#define DEFAULT_RATELIMIT_BURST    10
#define RATELIMIT_STATE_INIT(name, i, b) { .interval = (i), .burst = (b) }
#define DEFINE_RATELIMIT_STATE(name, i, b) struct ratelimit_state name = RATELIMIT_STATE_INIT(name, i, b)
int ___ratelimit(struct ratelimit_state *rs, const char *func);
#define __ratelimit(rs) ___ratelimit(rs, __func__)
#define printk_ratelimited(fmt, ...) ({ \
    static DEFINE_RATELIMIT_STATE(_rs, DEFAULT_RATELIMIT_INTERVAL, DEFAULT_RATELIMIT_BURST); \
    if (__ratelimit(&_rs)) printk(fmt, ##__VA_ARGS__); })
#define pr_err_ratelimited(fmt, ...)  printk_ratelimited(KERN_ERR pr_fmt(fmt), ##__VA_ARGS__)
#define pr_warn_ratelimited(fmt, ...) printk_ratelimited(KERN_WARNING pr_fmt(fmt), ##__VA_ARGS__)
#define pr_info_ratelimited(fmt, ...) printk_ratelimited(KERN_INFO pr_fmt(fmt), ##__VA_ARGS__)
#define printk_once(fmt, ...) ({ static bool __once; if (!__once) { __once = true; printk(fmt, ##__VA_ARGS__); } })
#define pr_info_once(fmt, ...) printk_once(KERN_INFO pr_fmt(fmt), ##__VA_ARGS__)
#define pr_warn_once(fmt, ...) printk_once(KERN_WARNING pr_fmt(fmt), ##__VA_ARGS__)
#define pr_err_once(fmt, ...)  printk_once(KERN_ERR pr_fmt(fmt), ##__VA_ARGS__)

void ukc_warn(const char *file, int line, const char *cond);
void ukc_warn_fmt(const char *file, int line, const char *fmt, ...) __printf(3, 4);
void ukc_bug(const char *file, int line) __noreturn;
void ukc_panic(const char *fmt, ...) __printf(1, 2) __noreturn;
void ukc_dump_stack(void);
#define panic      ukc_panic
#define dump_stack ukc_dump_stack
#define WARN_ON(c)          ({ int __c = !!(c); if (unlikely(__c)) ukc_warn(__FILE__, __LINE__, #c); unlikely(__c); })
#define WARN(c, fmt, ...)   ({ int __c = !!(c); if (unlikely(__c)) ukc_warn_fmt(__FILE__, __LINE__, fmt, ##__VA_ARGS__); unlikely(__c); })
#define WARN_ON_ONCE(c)     ({ static bool __w; int __c = !!(c); if (unlikely(__c) && !__w) { __w = true; ukc_warn(__FILE__, __LINE__, #c); } unlikely(__c); })
#define WARN_ONCE(c, fmt, ...) ({ static bool __w; int __c = !!(c); \
    if (unlikely(__c) && !__w) { __w = true; ukc_warn_fmt(__FILE__, __LINE__, fmt, ##__VA_ARGS__); } unlikely(__c); })
#define BUG()               ukc_bug(__FILE__, __LINE__)
#define BUG_ON(c)           do { if (unlikely(c)) BUG(); } while (0)

#endif
