#include "evtrace.h"
#include <stdatomic.h>
#include <time.h>
#define CAP 65536u
static struct nvg_evtrace_rec ring[CAP];
static atomic_uint_fast64_t next;
static atomic_int enabled;
uint64_t nvg_evtrace_now(void){
    struct timespec t;if(clock_gettime(CLOCK_MONOTONIC,&t))return 0;
    return (uint64_t)t.tv_sec*1000000000u+(uint64_t)t.tv_nsec;
}
int nvg_evtrace_on(void){return atomic_load_explicit(&enabled,memory_order_relaxed);}
void nvg_evtrace_record(uint32_t kind,int32_t a,int32_t b,int32_t c,int32_t result,uint64_t start_ns){
    if(!nvg_evtrace_on())return;
    uint64_t end=nvg_evtrace_now(),i=atomic_fetch_add(&next,1);
    if(i>=CAP)return;  /* full: later records are dropped, never overwritten */
    ring[i]=(struct nvg_evtrace_rec){kind,a,b,c,result,0,start_ns,end>=start_ns?end-start_ns:0};
}
void nvg_evtrace_enable(int on){
    if(on)atomic_store(&next,0);
    atomic_store(&enabled,on?1:0);
}
uint64_t nvg_evtrace_read(struct nvg_evtrace_rec *out,uint64_t cap){
    uint64_t n=atomic_load(&next);if(n>CAP)n=CAP;if(n>cap)n=cap;
    for(uint64_t i=0;i<n;i++)out[i]=ring[i];
    return n;
}
