#ifndef NVG_IO_TRACE_H
#define NVG_IO_TRACE_H
#include <stdatomic.h>
#include <stdio.h>
#include <errno.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
static atomic_uint nvg_io_budget;
/* NVG_VM_TRACE=1 (diagnostic runs) lifts the budget so late events stay visible */
#define NVG_IO_ENABLE(name) void name(void){const char *e=getenv("NVG_VM_TRACE");atomic_store(&nvg_io_budget,e&&e[0]=='1'?65536u:512u);}
static inline int nvg_io_take(void){
    unsigned n=atomic_load(&nvg_io_budget);
    while(n&&!atomic_compare_exchange_weak(&nvg_io_budget,&n,n-1)){}
    return n!=0;
}
/* One line, built here and written in one call, so that another thread's (or stdout's) output cannot land inside it.
 * Control bytes escaped; a text that does not fit is cut. No guest memory writes. */
static inline void nvg_io_log(const char *op,const char *path,size_t limit,long rc,int ge,unsigned long detail){
    if(!nvg_io_take())return;
    int saved=errno;
    char line[2048];
    int k=snprintf(line,sizeof line-8,"NVG_IO op=%s rc=%ld guest_errno=%d detail=0x%lx text=\"",op,rc,rc<0?ge:0,detail);
    size_t n=k<0?0:(size_t)k<sizeof line-8?(size_t)k:sizeof line-9;
    if(!path){memcpy(line+n,"(null)",6);n+=6;}
    else for(size_t i=0;i<limit&&path[i]&&n<sizeof line-6;i++){
        unsigned char c=(unsigned char)path[i];
        if(c<32||c>=127||c=='\\'||c=='"')n+=(size_t)snprintf(line+n,5,"\\x%02x",(unsigned)c);
        else line[n++]=(char)c;
    }
    line[n++]='"';line[n++]='\n';
    fwrite(line,1,n,stderr);fflush(stderr);errno=saved;
}
#endif
