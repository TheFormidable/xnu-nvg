/* Linux x86-64 ABI adapters. No device access or arbitrary syscall forwarding.
 * All guest heap allocations use one host malloc family; do not mix allocators. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <errno.h>
#include <time.h>
#include <sys/time.h>
#include <limits.h>
#ifdef __APPLE__
#include <malloc/malloc.h>
#else
#include <malloc.h>
#endif
_Static_assert(sizeof(void*)==8 && sizeof(long)==8,"LP64 required");
static _Thread_local int linux_errno;
int *nvg_errno_location(void) { return &linux_errno; }
void *nvg_malloc(size_t n) {
    if(n>PTRDIFF_MAX){linux_errno=12;return NULL;}
    void *p=malloc(n?n:1);if(!p)linux_errno=12;return p;
}
void *nvg_calloc(size_t n,size_t s) {
    if(s && n>PTRDIFF_MAX/s){linux_errno=12;return NULL;}
    void *p=calloc(n&&s?n:1,n&&s?s:1);if(!p)linux_errno=12;return p;
}
void nvg_free(void *p){free(p);}
void *nvg_realloc(void *p,size_t n) {
    if(p && !n){free(p);return NULL;}
    if(n>PTRDIFF_MAX){linux_errno=12;return NULL;}
    void *q=realloc(p,n?n:1);if(!q)linux_errno=12;return q;
}
size_t nvg_malloc_usable_size(void *p){
    if(!p)return 0;
#ifdef __APPLE__
    return malloc_size(p);
#else
    return malloc_usable_size(p);
#endif
}
int nvg_posix_memalign(void **out,size_t align,size_t n){
    if(!out || align<sizeof(void*) || (align&(align-1)))return 22;
    if(n>PTRDIFF_MAX)return 12;
    void *p=NULL;int rc=posix_memalign(&p,align,n?n:1);
    if(rc)return rc==EINVAL?22:12;
    *out=p;return 0;
}
/* GNU memalign rounds a non-power-of-two alignment upward and accepts
 * small alignments. Use the same allocator family as nvg_free/realloc. */
void *nvg_memalign(size_t align,size_t n){
    if(n>PTRDIFF_MAX||align>PTRDIFF_MAX){linux_errno=12;return NULL;}
    size_t rounded=sizeof(void*);
    while(rounded<align){
        if(rounded>PTRDIFF_MAX/2){linux_errno=22;return NULL;}
        rounded*=2;
    }
    void *p=NULL;
    int saved=errno,rc=posix_memalign(&p,rounded,n?n:1);errno=saved;
    if(rc){linux_errno=rc==EINVAL?22:12;return NULL;}
    return p;
}
/* SysV/glibc mallinfo returns a 40-byte struct by hidden result pointer.
 * Darwin exposes zone statistics, not ptmalloc's arena/bin topology.
 * Report actual default-zone bytes in the closest aggregate fields;
 * unsupported fields stay zero, never invent free-chunk counts. */
struct nvg_mallinfo {
    int32_t arena,ordblks,smblks,hblks,hblkhd,usmblks,fsmblks,uordblks,fordblks,keepcost;
};
_Static_assert(sizeof(struct nvg_mallinfo)==40,"Linux mallinfo layout");
static int32_t stat_int(size_t n){return n>INT32_MAX?INT32_MAX:(int32_t)n;}
struct nvg_mallinfo nvg_worker_mallinfo(void){
    struct nvg_mallinfo out={0};int saved=errno;
#ifdef __APPLE__
    malloc_statistics_t stats={0};
    malloc_zone_statistics(malloc_default_zone(),&stats);
    out.arena=stat_int(stats.size_allocated);
    out.uordblks=stat_int(stats.size_in_use);
    out.fordblks=stat_int(stats.size_allocated>=stats.size_in_use?stats.size_allocated-stats.size_in_use:0);
#else
    struct mallinfo2 stats=mallinfo2();
    out=(struct nvg_mallinfo){stat_int(stats.arena),stat_int(stats.ordblks),stat_int(stats.smblks),stat_int(stats.hblks),
        stat_int(stats.hblkhd),stat_int(stats.usmblks),stat_int(stats.fsmblks),stat_int(stats.uordblks),stat_int(stats.fordblks),stat_int(stats.keepcost)};
#endif
    errno=saved;return out;
}
struct nvg_timespec { int64_t sec,nsec; };
struct nvg_timeval { int64_t sec,usec; };
static int time_error(int e){
    switch(e){
        case EINVAL:linux_errno=22;break;
        case EFAULT:linux_errno=14;break;
        case EPERM:linux_errno=1;break;
        case EOVERFLOW:linux_errno=75;break;
        default:linux_errno=5;break;
    }
    return -1;
}
int nvg_clock_gettime(int id,struct nvg_timespec *out){
    if(!out)return time_error(EFAULT);
    clockid_t c;
    switch(id){
        case 0:c=CLOCK_REALTIME;break;
        case 1:c=CLOCK_MONOTONIC;break;
        case 2:c=CLOCK_PROCESS_CPUTIME_ID;break;
        case 3:c=CLOCK_THREAD_CPUTIME_ID;break;
        default:return time_error(EINVAL);
    }
    struct timespec t;
    if(clock_gettime(c,&t))return time_error(errno);
    out->sec=t.tv_sec;out->nsec=t.tv_nsec;return 0;
}
int nvg_gettimeofday(struct nvg_timeval *out,void *tz){
    /* Legacy timezone output not implemented. Never pass Linux layout to Darwin. */
    if(tz)return time_error(EINVAL);
    if(!out)return time_error(EFAULT);
    struct timeval t;
    if(gettimeofday(&t,NULL))return time_error(errno);
    out->sec=t.tv_sec;out->usec=t.tv_usec;return 0;
}
