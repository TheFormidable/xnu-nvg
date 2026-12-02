#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <errno.h>
int nvg_worker_backtrace(void **,int);
static __attribute__((noinline)) int nested(void **out,int n){
    int result=nvg_worker_backtrace(out,n);
    assert(result>0);return result;
}
int main(void){
    struct {uintptr_t before;void *pcs[8];uintptr_t after;} x={.before=123,.after=456};
    errno=EBUSY;int n=nested(x.pcs,8);
    assert(n>=1&&n<=8&&x.pcs[0]&&x.before==123&&x.after==456&&errno==EBUSY);
    assert(nested(x.pcs,1)==1);
    assert(!nvg_worker_backtrace(x.pcs,0)&&!nvg_worker_backtrace(NULL,8));
    puts("WORKER_BACKTRACE_FIXTURE PASS: bounded native trace, first PC, canaries");
}
