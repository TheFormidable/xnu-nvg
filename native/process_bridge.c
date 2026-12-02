/* These non-returning functions are EXCLUSIVELY for an independently
 * launched guest worker process, never the embedding application.
 * The resolver does not expose them in either default RW profile.
 * Caller must stop other guest threads before orderly termination. */
#include <stdlib.h>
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
_Noreturn void nvg_worker_abort(void){abort();}
