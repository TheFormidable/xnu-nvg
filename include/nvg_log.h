/* nvg_log.h - one line to the unified log, from any process.

   syslog(3) lines from a sandboxed process never reach the unified log: on 14-dic Firefox's GPU process (WebGL through
   Apple's GL on NVGMetal) loaded NVGMetal and libnvg_abi, got a nil render encoder and crashed, and none of their lines
   was in `log show`, while the same lines from the parent process were. os_log goes through logd, which every sandbox
   allows (the same GPU process logged TCC and CFPrefs lines). The text is %{public}, so the reasons are readable.
   NVG_LOG_STDERR=1 in the environment also copies each line to stderr (the command-line tools set it). */
#ifndef NVG_LOG_H
#define NVG_LOG_H
#ifdef __APPLE__
#include <os/log.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

static inline os_log_t nvg_log_handle(void)
{
    static os_log_t h;                                   /* a race only creates the same handle twice */
    if (!h) h = os_log_create("com.theformidable.xnu-nvg.metal", "nvgmetal");
    return h;
}
static inline void nvg_log_v(const char *fmt, va_list a)
{
    char t[1536];
    vsnprintf(t, sizeof t, fmt, a);
    os_log(nvg_log_handle(), "%{public}s", t);
    const char *e = getenv("NVG_LOG_STDERR");
    if (e && *e == '1') fprintf(stderr, "%s\n", t);
}
static inline void nvg_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static inline void nvg_log(const char *fmt, ...)
{
    va_list a; va_start(a, fmt); nvg_log_v(fmt, a); va_end(a);
}
#endif
#endif
