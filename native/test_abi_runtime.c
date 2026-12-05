#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <signal.h>
#include <unistd.h>
#include <sys/wait.h>
int *nvg_errno_location(void);
void *nvg_malloc(size_t);
void *nvg_calloc(size_t,size_t);
void *nvg_realloc(void*,size_t);
void nvg_free(void*);
size_t nvg_malloc_usable_size(void*);
int nvg_posix_memalign(void**,size_t,size_t);
void *nvg_memalign(size_t,size_t);
struct nvg_mallinfo {int32_t arena,ordblks,smblks,hblks,hblkhd,usmblks,fsmblks,uordblks,fordblks,keepcost;};
struct nvg_mallinfo nvg_worker_mallinfo(void);
int nvg_guest_heap_describe(const void*,char*,size_t);
void nvg_guest_heap_range(uintptr_t,uintptr_t);
void nvg_guest_heap_stats(uint64_t out[3]);
enum {HEAP_LIVE,HEAP_FREED,HEAP_GUEST_IMAGE,HEAP_UNKNOWN};
static unsigned char fake_image[4096];   /* stands in for a loaded vendor ELF image */
#ifdef __APPLE__
/* Run op in a child; it must die by SIGABRT after one NVG_GUEST_HEAP_FATAL line that names want. */
static void expect_heap_fatal(void (*op)(void),const char *want){
    int fd[2];assert(!pipe(fd));
    pid_t pid=fork();assert(pid>=0);
    if(!pid){dup2(fd[1],2);close(fd[0]);op();_exit(0);}
    close(fd[1]);
    char buf[2048];size_t n=0;ssize_t r;
    while(n<sizeof(buf)-1&&(r=read(fd[0],buf+n,sizeof(buf)-1-n))>0)n+=(size_t)r;
    buf[n]=0;close(fd[0]);
    int st=0;assert(waitpid(pid,&st,0)==pid);
    if(!(WIFSIGNALED(st)&&WTERMSIG(st)==SIGABRT&&strstr(buf,"NVG_GUEST_HEAP_FATAL")&&strstr(buf,want))){
        fprintf(stderr,"heap fatal test: status %#x, wanted '%s', got: %s\n",st,want,buf);assert(0);}
    fputs(buf,stdout);
}
static void realloc_interior(void){unsigned char *p=nvg_malloc(256);nvg_realloc(p+16,512);}
static void realloc_freed(void){void *p=nvg_malloc(96);nvg_free(p);nvg_realloc(p,512);}
static void free_image(void){nvg_free(fake_image+64);}
static void free_twice(void){void *p=nvg_malloc(40);nvg_free(p);nvg_free(p);}
#endif
/* Provenance of pointers handed back to free/realloc (DockHelper abort in _realloc, 23rd K1). */
static void heap_provenance(void){
    char d[512];uint64_t before[3],after[3];
    nvg_guest_heap_stats(before);
    unsigned char *p=nvg_realloc(NULL,24);assert(p);memset(p,7,24);
    p=nvg_realloc(p,4096);assert(p&&p[23]==7);
    p=nvg_realloc(p,8);assert(p&&p[7]==7);
    void *a=NULL;assert(!nvg_posix_memalign(&a,256,100));a=nvg_realloc(a,10000);assert(a);
    nvg_free(a);nvg_free(p);nvg_free(NULL);
    nvg_guest_heap_stats(after);assert(after[0]==before[0]&&after[1]==before[1]);
#ifdef __APPLE__
    p=nvg_malloc(64);assert(nvg_guest_heap_describe(p,d,sizeof(d))==HEAP_LIVE);nvg_free(p);
#endif
    p=nvg_malloc(72);uintptr_t was=(uintptr_t)p;__asm__("" : "+r"(was));nvg_free(p);
    assert(nvg_guest_heap_describe((void *)was,d,sizeof(d))==HEAP_FREED&&strstr(d,"class=freed")&&strstr(d,"guest pc 0x"));
    nvg_guest_heap_range((uintptr_t)fake_image,(uintptr_t)fake_image+sizeof(fake_image));
    assert(nvg_guest_heap_describe(fake_image+64,d,sizeof(d))==HEAP_GUEST_IMAGE&&strstr(d,"guest code +0x40"));
    int local=0;
    assert(nvg_guest_heap_describe(&local,d,sizeof(d))==HEAP_UNKNOWN&&strstr(d,"class=unknown"));
#ifdef __APPLE__
    expect_heap_fatal(realloc_interior,"op=realloc size=512");
    expect_heap_fatal(realloc_interior,"class=unknown");
    expect_heap_fatal(realloc_freed,"class=freed");
    expect_heap_fatal(free_image,"op=free");
    expect_heap_fatal(free_image,"class=guest-image");
    expect_heap_fatal(free_twice,"class=freed");
    puts("GUEST_HEAP_PROVENANCE_FIXTURE PASS: unowned pointers stop with a named report (interior, freed, image, double free)");
#else
    puts("GUEST_HEAP_PROVENANCE_FIXTURE PASS: classification and accounting (fatal path needs Darwin's zone ownership query)");
#endif
    nvg_guest_heap_range(0,0);
}
struct nvg_timespec {int64_t sec,nsec;};
struct nvg_timeval {int64_t sec,usec;};
int nvg_clock_gettime(int,struct nvg_timespec*);
int nvg_gettimeofday(struct nvg_timeval*,void*);
static void *thread(void *unused){
    (void)unused;
    assert(*nvg_errno_location()==0);
    *nvg_errno_location()=22;
    assert(nvg_malloc(SIZE_MAX)==NULL && *nvg_errno_location()==12);
    return NULL;
}
int main(void){
    int *e=nvg_errno_location();*e=77;
    unsigned char *p=nvg_calloc(8,4);assert(p);
    for(size_t i=0;i<32;i++)assert(p[i]==0);
    memset(p,0x5a,32);
    p=nvg_realloc(p,128);assert(p);
    for(size_t i=0;i<32;i++)assert(p[i]==0x5a);
    assert(nvg_malloc_usable_size(p)>=128);
    assert(nvg_realloc(p,0)==NULL && *e==77);
    assert(nvg_calloc(SIZE_MAX,2)==NULL && *e==12);
    *e=77;void *q=NULL;
    assert(nvg_posix_memalign(&q,3,128)==22 && !q && *e==77);
    assert(!nvg_posix_memalign(&q,64,128)&&q&&((uintptr_t)q%64)==0);
    nvg_free(q);
    q=nvg_malloc(0);assert(q);nvg_free(q);
    *e=77;
    const size_t alignments[]={0,1,8,16,64,96,4096};
    const size_t expected[]={8,8,8,16,64,128,4096};
    for(size_t i=0;i<sizeof(alignments)/sizeof(alignments[0]);i++){
        unsigned char *v=nvg_memalign(alignments[i],129);
        assert(v&&((uintptr_t)v%expected[i])==0&&*e==77);
        memset(v,0x5a,129);assert(nvg_malloc_usable_size(v)>=129);
        v=nvg_realloc(v,256);assert(v);
        for(size_t k=0;k<129;k++)assert(v[k]==0x5a);
        nvg_free(v);
    }
    q=nvg_memalign(4096,0);assert(q&&((uintptr_t)q%4096)==0);nvg_free(q);
    assert(!nvg_memalign(64,SIZE_MAX)&&*e==12);
    assert(!nvg_memalign(SIZE_MAX,64)&&*e==12);
    struct nvg_mallinfo before=nvg_worker_mallinfo();
    void *held[256];
    for(unsigned i=0;i<256;i++){held[i]=nvg_malloc(1024);assert(held[i]);memset(held[i],1,1024);}
    struct nvg_mallinfo after=nvg_worker_mallinfo();
    assert(sizeof(after)==40&&after.uordblks>=before.uordblks&&after.uordblks>0&&after.arena>=0&&after.fordblks>=0);
    for(unsigned i=0;i<256;i++)nvg_free(held[i]);
    puts("WORKER_MALLINFO_FIXTURE PASS: 40-byte return ABI, native allocator statistics");
    heap_provenance();
    puts("WORKER_MEMALIGN_FIXTURE PASS: rounded alignment, shared allocator, overflow");
    struct nvg_timespec t;struct nvg_timeval tv;
    for(int i=0;i<4;i++){assert(!nvg_clock_gettime(i,&t));assert(t.sec>=0&&t.nsec>=0&&t.nsec<1000000000);}
    assert(nvg_clock_gettime(999,&t)==-1&&*e==22);
    assert(!nvg_gettimeofday(&tv,NULL)&&tv.sec>0&&tv.usec>=0&&tv.usec<1000000);
    *e=77;pthread_t th;assert(!pthread_create(&th,NULL,thread,NULL));assert(!pthread_join(th,NULL));assert(*e==77);
    puts("LINUX_ABI_FIXTURE PASS: allocation, overflow, alignment, clocks and thread-local errno");
}
