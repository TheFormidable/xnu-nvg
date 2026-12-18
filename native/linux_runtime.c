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
#include <stdio.h>
#include <unistd.h>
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
static void *nvg_malloc_at(size_t n,uintptr_t pc){
    if(n>PTRDIFF_MAX){linux_errno=12;return NULL;}
    void *p=malloc(n?n:1);if(!p)linux_errno=12;return track_at(p,pc);
}
void *nvg_malloc(size_t n){return nvg_malloc_at(n,(uintptr_t)__builtin_return_address(0));}
void *nvg_calloc(size_t n,size_t s) {
    if(s && n>PTRDIFF_MAX/s){linux_errno=12;return NULL;}
    void *p=calloc(n&&s?n:1,n&&s?s:1);if(!p)linux_errno=12;return track(p);
}
/* Provenance of guest pointers handed to free/realloc. Every adapter that
 * gives the guest heap memory uses the host malloc family, so a pointer that
 * no malloc zone owns did not come from us: it was freed already, points
 * inside a block, or is not heap memory at all. Darwin's free/realloc abort
 * on such a pointer with no word about who passed it; here the owner is
 * looked up first (the same lookup Darwin does, then reused for the zone
 * call, so the hot path costs nothing extra) and an unowned pointer stops
 * the process with a report naming the pointer, the guest caller and what is
 * known about it. Nothing is guessed or repaired: the call never succeeds.
 * Linux hosts have no ownership query; there glibc keeps its own checks. */
#define FREED_MAX 4096u
static struct {uintptr_t p,pc,size;} freed[FREED_MAX];   /* diagnostics only */
static unsigned freed_slot(uintptr_t p){return (unsigned)((p>>4)*2654435761u)%FREED_MAX;}
static void freed_note(uintptr_t p,uintptr_t pc,size_t size){
    unsigned i=freed_slot(p);
    __atomic_store_n(&freed[i].pc,pc,__ATOMIC_RELAXED);
    __atomic_store_n(&freed[i].size,size,__ATOMIC_RELAXED);
    __atomic_store_n(&freed[i].p,p,__ATOMIC_RELEASE);
}
enum {NVG_HEAP_LIVE=0,NVG_HEAP_FREED=1,NVG_HEAP_GUEST_IMAGE=2,NVG_HEAP_UNKNOWN=3};
static const char *const heap_class_name[]={"live","freed","guest-image","unknown"};
#ifdef __APPLE__
typedef malloc_zone_t *heap_owner_t;
static heap_owner_t heap_owner(const void *p){return malloc_zone_from_ptr(p);}
#define heap_free(z,p) malloc_zone_free((z),(p))
#define heap_realloc(z,p,n) malloc_zone_realloc((z),(p),(n))
/* The crash report's "Application Specific Information" reads this section
 * of every loaded image (same layout LLVM's PrettyStackTrace publishes). */
static struct {uint64_t version,message,signature_string,backtrace,message2,thread,dialog_mode,abort_cause;}
    crash_info __attribute__((section("__DATA,__crash_info"),used))={5,0,0,0,0,0,0,0};
#else
typedef int heap_owner_t;
static heap_owner_t heap_owner(const void *p){(void)p;return 1;}
#define heap_free(z,p) ((void)(z),free(p))
#define heap_realloc(z,p,n) ((void)(z),realloc((p),(n)))
#endif
/* Module naming comes from the link bridge when it is linked in (libnvg_abi);
 * this weak fallback answers "not found" in builds without it. */
__attribute__((weak)) int nvg_link_name_address(uintptr_t a,char *name,size_t len,uintptr_t *off){
    (void)a;(void)name;(void)len;(void)off;return 0;
}
static void name_addr(uintptr_t a,char *buf,size_t len){
    char mod[64];uintptr_t off=0;
    if(a&&nvg_link_name_address(a,mod,sizeof(mod),&off))snprintf(buf,len," (%s+%#lx)",mod,(unsigned long)off);
    else if(code_lo&&a>=code_lo&&a<code_hi)snprintf(buf,len," (guest code +%#lx)",(unsigned long)(a-code_lo));
    else buf[0]=0;
}
/* Classify p and describe it in buf. Exported for tests and tools. */
int nvg_guest_heap_describe(const void *p,char *buf,size_t len){
    uintptr_t a=(uintptr_t)p;int cls;
    unsigned i=freed_slot(a);
    uintptr_t fp=__atomic_load_n(&freed[i].p,__ATOMIC_ACQUIRE);
    uintptr_t fpc=__atomic_load_n(&freed[i].pc,__ATOMIC_RELAXED),fsz=__atomic_load_n(&freed[i].size,__ATOMIC_RELAXED);
    char mod[96],at[96];uintptr_t off=0;
    int in_module=a&&nvg_link_name_address(a,mod,sizeof(mod)-16,&off);
#ifdef __APPLE__
    if(p&&heap_owner(p))cls=NVG_HEAP_LIVE;else
#endif
    if(a&&fp==a)cls=NVG_HEAP_FREED;
    else if(in_module||(code_lo&&a>=code_lo&&a<code_hi))cls=NVG_HEAP_GUEST_IMAGE;
    else cls=NVG_HEAP_UNKNOWN;
    if(buf&&len){
        if(cls==NVG_HEAP_FREED){
            name_addr(fpc,at,sizeof(at));
            snprintf(buf,len,"ptr=%#lx class=freed (last freed through nvg_free/nvg_realloc by guest pc %#lx%s, %lu bytes)",
                (unsigned long)a,(unsigned long)fpc,at,(unsigned long)fsz);
        }else if(cls==NVG_HEAP_GUEST_IMAGE){
            name_addr(a,at,sizeof(at));
            snprintf(buf,len,"ptr=%#lx class=guest-image%s (inside a loaded ELF image: static data, never heap)",(unsigned long)a,at);
        }else snprintf(buf,len,"ptr=%#lx class=%s%s",(unsigned long)a,heap_class_name[cls],
                cls==NVG_HEAP_UNKNOWN?" (not the start of any host malloc block: interior pointer, foreign memory or a block freed outside nvg_free)":"");
    }
    return cls;
}
__attribute__((noreturn,noinline,cold))
static void heap_fatal(const char *op,const void *p,size_t n,uintptr_t pc){
    static char msg[640];char what[384],where[96];
    nvg_guest_heap_describe(p,what,sizeof(what));
    name_addr(pc,where,sizeof(where));
    snprintf(msg,sizeof(msg),"NVG_GUEST_HEAP_FATAL op=%s size=%lu caller=%#lx%s %s\n",op,(unsigned long)n,(unsigned long)pc,where,what);
#ifdef __APPLE__
    __atomic_store_n(&crash_info.message,(uint64_t)(uintptr_t)msg,__ATOMIC_RELEASE);
#endif
    size_t len=strlen(msg);
    for(size_t off=0;off<len;){ssize_t w=write(2,msg+off,len-off);if(w<=0)break;off+=(size_t)w;}
    abort();
}
void nvg_free(void *p){
    if(!p)return;
    heap_owner_t z=heap_owner(p);
    if(!z)heap_fatal("free",p,0,(uintptr_t)__builtin_return_address(0));
    size_t sz=block_size(p);
    untrack(p);freed_note((uintptr_t)p,(uintptr_t)__builtin_return_address(0),sz);
    heap_free(z,p);
}
void *nvg_realloc(void *p,size_t n) {
    if(!p)return nvg_malloc_at(n,(uintptr_t)__builtin_return_address(0));
    heap_owner_t z=heap_owner(p);
    if(!z)heap_fatal("realloc",p,n,(uintptr_t)__builtin_return_address(0));
    if(!n){size_t sz=block_size(p);untrack(p);freed_note((uintptr_t)p,(uintptr_t)__builtin_return_address(0),sz);heap_free(z,p);return NULL;}
    if(n>PTRDIFF_MAX){linux_errno=12;return NULL;}
    size_t old=block_size(p);
    uintptr_t was=(uintptr_t)p;   /* the old block's address, only as a table key (never dereferenced) */
    __asm__("" : "+r"(was));       /* an opaque integer to GCC's -Wuse-after-free, which follows p into site_del */
    void *q=heap_realloc(z,p,n);if(!q){linux_errno=12;return NULL;}
    if((uintptr_t)q!=was){site_del((void *)was);site_add(q,(uintptr_t)__builtin_return_address(0));
        freed_note(was,(uintptr_t)__builtin_return_address(0),old);}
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

/* The Linux driver installs its data files in /usr/share/nvidia (libnvoptix reads its denoiser weights, nvoptix.bin,
 * from there). Here they sit next to the driver libraries: a read-only open of /usr/share/nvidia/NAME is served from
 * the directory the loader names. Nothing is invented: a file that is not there is still ENOENT. */
static char data_dir[1024];
static pthread_mutex_t data_lock=PTHREAD_MUTEX_INITIALIZER;
int nvg_guest_set_data_dir(const char *dir){
    if(!dir||dir[0]!='/'||strlen(dir)>=sizeof data_dir)return 22;
    pthread_mutex_lock(&data_lock);memcpy(data_dir,dir,strlen(dir)+1);pthread_mutex_unlock(&data_lock);return 0;
}
const char *nvg_guest_data_path(const char *path,char *out,size_t cap){
    static const char prefix[]="/usr/share/nvidia/";
    if(!path||strncmp(path,prefix,sizeof prefix-1))return path;
    const char *name=path+sizeof prefix-1;
    if(!*name||strchr(name,'/')||!strcmp(name,".")||!strcmp(name,".."))return path;
    pthread_mutex_lock(&data_lock);
    int n=data_dir[0]?snprintf(out,cap,"%s/%s",data_dir,name):-1;
    pthread_mutex_unlock(&data_lock);
    return n>0&&(size_t)n<cap?out:path;
}
