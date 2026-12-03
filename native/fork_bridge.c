/* Final worker-only import adapters. No fabricated glibc release. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE 1
#endif
#include "guest_fd.h"
#include "vfd.h"
#include <pthread.h>
#include <unistd.h>
#include <errno.h>
#include <stdio.h>
#if defined(__GLIBC__)
#include <gnu/libc-version.h>
#endif
int *nvg_errno_location(void);
const char *nvg_worker_gnu_get_libc_version(void){
#if defined(__GLIBC__)
    return gnu_get_libc_version();
#else
    /* A stable explicit non-glibc marker. The numeric prefix is zero,
     * not a claim of a GNU release or private glibc ABI compatibility. */
    int saved=errno;
    fputs("NVG_GLIBC_IDENTITY non_glibc_host version=0.0-xnu-nvg\n",stderr);
    errno=saved;
    return "0.0-xnu-nvg";
#endif
}
static int fail(int e){*nvg_errno_location()=e;return -1;}
int nvg_worker_fork(void){
#ifdef __APPLE__
    /* Sticky pthread history, deliberately stricter than current thread
     * count. Only an independently launched, never-threaded worker before
     * GPU backend initialization may enter native fork. Not signal-safe;
     * caller must serialize host activity and must not invoke in callbacks
     * or signal handlers. Do not attempt to repair arbitrary held locks. */
    if(!pthread_main_np()||pthread_is_threaded_np())return fail(11);
    if(!nvg_vfd_fork_allowed()||!nvg_guest_fork_allowed())return fail(95);
    int saved=errno;
    pid_t result=fork();int e=errno;errno=saved;
    if(result<0){
        switch(e){case EAGAIN:return fail(11);case ENOMEM:return fail(12);
        case EINTR:return fail(4);case ENOSYS:return fail(38);default:return fail(5);}
    }
    return (int)result;
#else
    /* No reviewed Linux worker fork lifecycle. */
    return fail(95);
#endif
}
