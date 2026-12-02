/* These non-returning functions are EXCLUSIVELY for an independently
 * launched guest worker process, never the embedding application.
 * The resolver does not expose them in either default RW profile.
 * Caller must stop other guest threads before orderly termination. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include <stdlib.h>
#include <signal.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include "link_bridge.h"
int nvg_guest_fflush(FILE *);
static atomic_flag exiting=ATOMIC_FLAG_INIT;
_Noreturn void nvg_worker_exit(int status){
    if(!atomic_flag_test_and_set_explicit(&exiting,memory_order_acq_rel)){
        nvg___cxa_finalize(NULL);
        (void)nvg_guest_fflush(NULL);
    }
    /* Never execute host atexit handlers. OS reclaims process resources. */
    _Exit(status);
}
_Noreturn void nvg_worker__exit(int status){_Exit(status);}
_Noreturn void nvg_worker_abort(void){
    /* Modern glibc abort does not flush stdio. Darwin's abort may flush
     * native FILE streams, including guest-owned FILEs. Do not invoke it.
     * No guest signal handlers are supported yet. Reset disposition and
     * unblock SIGABRT in this disposable worker, then terminate by signal. */
    struct sigaction sa={0};
    sa.sa_handler=SIG_DFL;
    sigset_t set;
    if(sigemptyset(&sa.sa_mask)==0 && sigemptyset(&set)==0 &&
       sigaddset(&set,SIGABRT)==0 &&
       sigaction(SIGABRT,&sa,NULL)==0 &&
       pthread_sigmask(SIG_UNBLOCK,&set,NULL)==0)
        (void)raise(SIGABRT);
    /* Defensive nonreturn if the OS refuses delivery. No flushing. */
    _Exit(128+SIGABRT);
}
