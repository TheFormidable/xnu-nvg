/* Linux x86-64 ABI adapters. No device access or arbitrary syscall forwarding.
 * All guest heap allocations use one host malloc family; do not mix allocators. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include <stdint.h>
#include <pthread.h>
#include <stddef.h>
#include <string.h>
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
/* Stage 144: guest allocation accounting for the lifecycle leak gate.
 * Counts only blocks handed to guest code through these adapters. */
static uint64_t guest_live_blocks,guest_live_bytes,guest_alloc_calls;
static size_t block_size(void *p){
#ifdef __APPLE__
    return malloc_size(p);
#else
    return malloc_usable_size(p);
#endif
}
/* Optional diagnostic: after nvg_guest_heap_mark(), remember the guest
 * caller of each new block (bounded open table) so blocks that survive a
 * VkDevice lifecycle can be attributed to a module offset. */
#define SITE_MAX 65536u
#define SITE_DEPTH 6
static struct {void *p;uintptr_t pc;size_t size;uintptr_t stack[SITE_DEPTH];} sites[SITE_MAX];
static uintptr_t code_lo,code_hi;
void nvg_guest_heap_range(uintptr_t lo,uintptr_t hi){code_lo=lo;code_hi=hi;}
static int site_on;static pthread_mutex_t site_lock=PTHREAD_MUTEX_INITIALIZER;
static void site_add(void *p,uintptr_t pc){
    if(!__atomic_load_n(&site_on,__ATOMIC_RELAXED)||!p)return;
    /* Heuristic stack scan (no frame pointers in vendor code): the first
     * words above this frame that point into the configured code range. */
    uintptr_t found[SITE_DEPTH]={0};unsigned nf=0;
    const uintptr_t *sp=(const uintptr_t *)__builtin_frame_address(0);
    for(unsigned w=0;w<256&&nf<SITE_DEPTH;w++){uintptr_t v=sp[w];if(code_lo&&v>=code_lo&&v<code_hi&&v!=pc)found[nf++]=v;}
    pthread_mutex_lock(&site_lock);
    unsigned h=(unsigned)(((uintptr_t)p>>4)*2654435761u)%SITE_MAX;
    for(unsigned k=0;k<SITE_MAX;k++){unsigned i=(h+k)%SITE_MAX;if(!sites[i].p){sites[i].p=p;sites[i].pc=pc;sites[i].size=block_size(p);memcpy(sites[i].stack,found,sizeof(found));break;}}
    pthread_mutex_unlock(&site_lock);
}
static void site_del(void *p){
    if(!__atomic_load_n(&site_on,__ATOMIC_RELAXED)||!p)return;
    pthread_mutex_lock(&site_lock);
    unsigned h=(unsigned)(((uintptr_t)p>>4)*2654435761u)%SITE_MAX;
    for(unsigned k=0;k<SITE_MAX;k++){unsigned i=(h+k)%SITE_MAX;if(!sites[i].p)break;
        if(sites[i].p==p){
            /* Backward-shift deletion keeps probe chains intact. */
            unsigned j=i;
            for(;;){j=(j+1)%SITE_MAX;if(!sites[j].p)break;
                unsigned want=(unsigned)(((uintptr_t)sites[j].p>>4)*2654435761u)%SITE_MAX;
                if((j>i&&(want<=i||want>j))||(j<i&&(want<=i&&want>j))){sites[i]=sites[j];i=j;}}
            sites[i].p=NULL;break;}}
    pthread_mutex_unlock(&site_lock);
}
void nvg_guest_heap_mark(int on){
    pthread_mutex_lock(&site_lock);memset(sites,0,sizeof(sites));__atomic_store_n(&site_on,on,__ATOMIC_RELAXED);pthread_mutex_unlock(&site_lock);
}
size_t nvg_guest_heap_sites(uintptr_t *pcs,size_t *sizes,uintptr_t *stacks,size_t cap){
    size_t n=0;pthread_mutex_lock(&site_lock);
    for(unsigned i=0;i<SITE_MAX&&n<cap;i++)if(sites[i].p){pcs[n]=sites[i].pc;sizes[n]=sites[i].size;if(stacks)memcpy(stacks+n*SITE_DEPTH,sites[i].stack,sizeof(sites[i].stack));n++;}
    pthread_mutex_unlock(&site_lock);return n;
}
#define track(p) track_at((p),(uintptr_t)__builtin_return_address(0))
static void *track_at(void *p,uintptr_t pc){
    site_add(p,pc);
    if(p){__atomic_add_fetch(&guest_live_blocks,1,__ATOMIC_RELAXED);__atomic_add_fetch(&guest_live_bytes,block_size(p),__ATOMIC_RELAXED);
        __atomic_add_fetch(&guest_alloc_calls,1,__ATOMIC_RELAXED);}
    return p;
}
static void untrack(void *p){
    site_del(p);
    if(p){__atomic_sub_fetch(&guest_live_blocks,1,__ATOMIC_RELAXED);__atomic_sub_fetch(&guest_live_bytes,block_size(p),__ATOMIC_RELAXED);}
}
void nvg_guest_heap_stats(uint64_t out[3]){
    out[0]=__atomic_load_n(&guest_live_blocks,__ATOMIC_RELAXED);
    out[1]=__atomic_load_n(&guest_live_bytes,__ATOMIC_RELAXED);
    out[2]=__atomic_load_n(&guest_alloc_calls,__ATOMIC_RELAXED);
}
void *nvg_malloc(size_t n) {
    if(n>PTRDIFF_MAX){linux_errno=12;return NULL;}
    void *p=malloc(n?n:1);if(!p)linux_errno=12;return track(p);
}
void *nvg_calloc(size_t n,size_t s) {
    if(s && n>PTRDIFF_MAX/s){linux_errno=12;return NULL;}
    void *p=calloc(n&&s?n:1,n&&s?s:1);if(!p)linux_errno=12;return track(p);
}
void nvg_free(void *p){untrack(p);free(p);}
void *nvg_realloc(void *p,size_t n) {
    if(p && !n){untrack(p);free(p);return NULL;}
    if(n>PTRDIFF_MAX){linux_errno=12;return NULL;}
    size_t old=p?block_size(p):0;
    uintptr_t was=(uintptr_t)p;   /* the old block's address, only as the site table's key (never dereferenced) */
    __asm__("" : "+r"(was));       /* an opaque integer to GCC's -Wuse-after-free, which follows p into site_del */
    void *q=realloc(p,n?n:1);if(!q){linux_errno=12;return NULL;}
    if(!was)return track(q);
    if((uintptr_t)q!=was){site_del((void *)was);site_add(q,(uintptr_t)__builtin_return_address(0));}
    __atomic_add_fetch(&guest_live_bytes,block_size(q),__ATOMIC_RELAXED);
    __atomic_sub_fetch(&guest_live_bytes,old,__ATOMIC_RELAXED);
    return q;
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
    *out=track(p);return 0;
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
    return track(p);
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
