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
    struct nvg_timespec t;struct nvg_timeval tv;
    for(int i=0;i<4;i++){assert(!nvg_clock_gettime(i,&t));assert(t.sec>=0&&t.nsec>=0&&t.nsec<1000000000);}
    assert(nvg_clock_gettime(999,&t)==-1&&*e==22);
    assert(!nvg_gettimeofday(&tv,NULL)&&tv.sec>0&&tv.usec>=0&&tv.usec<1000000);
    *e=77;pthread_t th;assert(!pthread_create(&th,NULL,thread,NULL));assert(!pthread_join(th,NULL));assert(*e==77);
    puts("LINUX_ABI_FIXTURE PASS: allocation, overflow, alignment, clocks and thread-local errno");
}
