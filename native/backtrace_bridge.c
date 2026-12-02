/* Bounded frame-pointer backtrace for trusted x86-64 worker code.
 * No DWARF unwinding or claim of complete traces across frame-pointer-less ELF.
 * First caller PC is real even if subsequent frames cannot be recovered. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _GNU_SOURCE 1
#endif
#include <pthread.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <errno.h>
#include <execinfo.h>
_Static_assert(sizeof(void*)==8,"LP64");
__attribute__((noinline)) int nvg_worker_backtrace(void **out,int capacity){
    if(!out||capacity<=0)return 0;
    int saved=errno;
#ifdef __APPLE__
    pthread_t self=pthread_self();
    uintptr_t hi=(uintptr_t)pthread_get_stackaddr_np(self);
    size_t bytes=pthread_get_stacksize_np(self);
    if(!bytes||hi<bytes){errno=saved;return 0;}
    uintptr_t lo=hi-bytes;
    uintptr_t frame=(uintptr_t)__builtin_frame_address(0);
    void *caller=__builtin_return_address(0);
    int n=0;
    if(caller)out[n++]=caller;
    /* Only read aligned two-word records inside the current native stack.
     * Frame pointers must move strictly upward. Stop rather than scan. */
    while(n<capacity&&frame>=lo&&hi>=16&&frame<=hi-16&&!(frame&7)){
        uintptr_t record[2];memcpy(record,(const void*)frame,sizeof(record));
        uintptr_t next=record[0];
        if(next<=frame||next<lo||next>hi-16||(next&7))break;
        frame=next;
        memcpy(record,(const void*)frame,sizeof(record));
        if(!record[1])break;
        out[n++]=(void*)record[1];
    }
    errno=saved;return n;
#else
    int n=backtrace(out,capacity);errno=saved;return n;
#endif
}
