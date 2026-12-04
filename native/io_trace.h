#ifndef NVG_IO_TRACE_H
#define NVG_IO_TRACE_H
#include <stdatomic.h>
#include <stdio.h>
#include <errno.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
static atomic_uint nvg_io_budget;
/* NVG_VM_TRACE=1 (diagnostic runs) lifts the budget so late events stay visible */
#define NVG_IO_ENABLE(name) void name(void){const char *e=getenv("NVG_VM_TRACE");atomic_store(&nvg_io_budget,e&&e[0]=='1'?65536u:512u);}
static inline int nvg_io_take(void){
    unsigned n=atomic_load(&nvg_io_budget);
    while(n&&!atomic_compare_exchange_weak(&nvg_io_budget,&n,n-1)){}
    return n!=0;
}
/* Escape control bytes; bounded output, no guest memory writes. */
static inline void nvg_io_text(const char *p,size_t limit){
    if(!p){fputs("(null)",stderr);return;}
    for(size_t i=0;i<limit&&p[i];i++){
        unsigned char c=(unsigned char)p[i];
        if(c<32||c>=127||c=='\\'||c=='"')fprintf(stderr,"\\x%02x",(unsigned)c);
        else fputc(c,stderr);
    }
}
static inline void nvg_io_log(const char *op,const char *path,size_t limit,long rc,int ge,unsigned long detail){
    if(!nvg_io_take())return;
    int saved=errno;
    fprintf(stderr,"NVG_IO op=%s rc=%ld guest_errno=%d detail=0x%lx text=\"",op,rc,rc<0?ge:0,detail);
    nvg_io_text(path,limit);
    fputs("\"\n",stderr);fflush(stderr);errno=saved;
}
#endif
