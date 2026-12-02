#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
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
    puts("WORKER_MEMALIGN_FIXTURE PASS: rounded alignment, shared allocator, overflow");
    struct nvg_timespec t;struct nvg_timeval tv;
    for(int i=0;i<4;i++){assert(!nvg_clock_gettime(i,&t));assert(t.sec>=0&&t.nsec>=0&&t.nsec<1000000000);}
    assert(nvg_clock_gettime(999,&t)==-1&&*e==22);
    assert(!nvg_gettimeofday(&tv,NULL)&&tv.sec>0&&tv.usec>=0&&tv.usec<1000000);
    *e=77;pthread_t th;assert(!pthread_create(&th,NULL,thread,NULL));assert(!pthread_join(th,NULL));assert(*e==77);
    puts("LINUX_ABI_FIXTURE PASS: allocation, overflow, alignment, clocks and thread-local errno");
}
