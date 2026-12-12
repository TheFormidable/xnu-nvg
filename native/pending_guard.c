/* Diagnostic-only fail-stop targets for the exact observed missing
 * function imports. Never registered as ABI implementations. */
#include <unistd.h>
#define GUARD(name) \
_Noreturn void nvg_pending_guard_##name(void){ \
    static const char msg[]="NVG_PENDING_CALL symbol=" #name "\n"; \
    if(write(STDERR_FILENO,msg,sizeof(msg)-1)<0){/* nothing left to report to */} \
    _exit(86); \
}
GUARD(backtrace)
GUARD(gnu_get_libc_version)
GUARD(lockf)
GUARD(sched_getaffinity)
GUARD(execv)
GUARD(execve)
GUARD(reference)
GUARD(mallinfo)
