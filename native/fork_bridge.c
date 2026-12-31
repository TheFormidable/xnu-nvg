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
#include "nvg_note.h"   /* its refusals, in the system's log; its lines on stderr, only when asked for */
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
    fprintf(stderr,"NVG_GLIBC_IDENTITY non_glibc_host version=0.0-xnu-nvg\n");
    errno=saved;
    return "0.0-xnu-nvg";
#endif
}
static int fail(int e){*nvg_errno_location()=e;return -1;}
/* Stage 146 (optional libcuda module): glibc __register_atfork. */
/* Handlers are kept; nvg_worker_fork refuses once any is registered, so they can never be skipped. */
#define ATFORK 64
static struct { void (*prepare)(void), (*parent)(void), (*child)(void); void *dso; } atfork[ATFORK];
static unsigned natfork;
static pthread_mutex_t atfork_lock = PTHREAD_MUTEX_INITIALIZER;
int nvg_atfork_registered(void) { pthread_mutex_lock(&atfork_lock); unsigned n = natfork; pthread_mutex_unlock(&atfork_lock); return n != 0; }
int nvg___register_atfork(void (*prepare)(void), void (*parent)(void), void (*child)(void), void *dso) {
    pthread_mutex_lock(&atfork_lock);
    int rc = 0;
    if (natfork == ATFORK) rc = 12;
    else { atfork[natfork].prepare = prepare; atfork[natfork].parent = parent; atfork[natfork].child = child; atfork[natfork].dso = dso; natfork++; }
    pthread_mutex_unlock(&atfork_lock);
    return rc;
}
/* fork_exec_bridge.c: the parent's side of glibc's fork for a fork that only execs. phase 0 runs the prepare
 * handlers in reverse registration order, phase 1 the parent handlers in registration order (glibc
 * __run_fork_handlers). Child handlers are never run here: the child is a fresh process image that has no guest. */
void nvg_atfork_run_parent_side(int phase){
    void (*h[ATFORK])(void);unsigned n;
    pthread_mutex_lock(&atfork_lock);n=natfork;
    for(unsigned i=0;i<n;i++)h[i]=phase?atfork[i].parent:atfork[n-1-i].prepare;
    pthread_mutex_unlock(&atfork_lock);
    for(unsigned i=0;i<n;i++)if(h[i])h[i]();
}
int nvg_worker_fork(void){
#ifdef __APPLE__
    /* Sticky pthread history, deliberately stricter than current thread
     * count. Only an independently launched, never-threaded worker before
     * GPU backend initialization may enter native fork. Not signal-safe;
     * caller must serialize host activity and must not invoke in callbacks
     * or signal handlers. Do not attempt to repair arbitrary held locks. */
    if(!pthread_main_np()||pthread_is_threaded_np())return fail(11);
    /* Stage 146: registered atfork handlers are not run by this bridge, so never fork past them. */
    if(!nvg_vfd_fork_allowed()||!nvg_guest_fork_allowed()||nvg_atfork_registered())return fail(95);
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
