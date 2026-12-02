/* Explicit diagnostic for disposable Intel macOS workers.
 * Signal handler uses only fixed storage and async-signal-safe write/_exit.
 * No stack dereference, unwinder or attempt to resume corrupted execution. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#include <signal.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/ucontext.h>
#include <errno.h>
static void append(char *s,unsigned *n,const char *v){while(*v&&*n<1000)s[(*n)++]=*v++;}
static void hex(char *s,unsigned *n,const char *name,uint64_t value){
    static const char digits[]="0123456789abcdef";
    append(s,n,name);append(s,n,"=0x");
    for(int i=60;i>=0;i-=4)if(*n<1000)s[(*n)++]=digits[(value>>i)&15u];
    append(s,n," ");
}
static void report(int sig,siginfo_t *info,void *context){
    char out[1024];unsigned n=0;
    ucontext_t *u=context;
    append(out,&n,"NVG_FAULT ");
    hex(out,&n,"signal",(unsigned)sig);
    if(info){hex(out,&n,"code",(unsigned)info->si_code);hex(out,&n,"addr",(uintptr_t)info->si_addr);}
    if(u&&u->uc_mcontext){
        const _STRUCT_X86_THREAD_STATE64 *s=&u->uc_mcontext->__ss;
        hex(out,&n,"rip",s->__rip);hex(out,&n,"rsp",s->__rsp);hex(out,&n,"rbp",s->__rbp);
        hex(out,&n,"rax",s->__rax);hex(out,&n,"rbx",s->__rbx);hex(out,&n,"rcx",s->__rcx);
        hex(out,&n,"rdx",s->__rdx);hex(out,&n,"rsi",s->__rsi);hex(out,&n,"rdi",s->__rdi);
        hex(out,&n,"r8",s->__r8);hex(out,&n,"r9",s->__r9);hex(out,&n,"r10",s->__r10);
        hex(out,&n,"r11",s->__r11);hex(out,&n,"r12",s->__r12);hex(out,&n,"r13",s->__r13);
        hex(out,&n,"r14",s->__r14);hex(out,&n,"r15",s->__r15);
        hex(out,&n,"rflags",s->__rflags);hex(out,&n,"fs",s->__fs);hex(out,&n,"gs",s->__gs);
    }
    append(out,&n,"\n");(void)write(STDERR_FILENO,out,n);_exit(128+sig);
}
static _Alignas(16) unsigned char altstack[65536];
int nvg_worker_fault_install(void){
    stack_t ss={.ss_sp=altstack,.ss_size=sizeof(altstack),.ss_flags=0};
    if(sigaltstack(&ss,NULL))return errno;
    struct sigaction sa={0};sa.sa_sigaction=report;sa.sa_flags=SA_SIGINFO|SA_ONSTACK|SA_RESETHAND;
    if(sigfillset(&sa.sa_mask))return errno;
    const int sigs[]={SIGSEGV,SIGBUS,SIGILL,SIGFPE,SIGTRAP};
    for(unsigned i=0;i<sizeof(sigs)/sizeof(sigs[0]);i++)if(sigaction(sigs[i],&sa,NULL))return errno;
    return 0;
}
#else
int nvg_worker_fault_install(void){return 95;}
#endif
