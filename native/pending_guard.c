/* Diagnostic-only fail-stop targets for the exact observed missing
 * function imports. Never registered as ABI implementations. */
#include <unistd.h>
#define GUARD(name) \
_Noreturn void nvg_pending_guard_##name(void){ \
    static const char msg[]="NVG_PENDING_CALL symbol=" #name "\n"; \
    (void)write(STDERR_FILENO,msg,sizeof(msg)-1); \
    _exit(86); \
}
GUARD(backtrace)
GUARD(gnu_get_libc_version)
GUARD(lockf)
GUARD(sched_getaffinity)
GUARD(execv)
GUARD(execve)
GUARD(fork)
GUARD(mallinfo)
