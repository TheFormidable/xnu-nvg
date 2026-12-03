#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
extern int nvg_worker_setjmp(void *) __attribute__((returns_twice));
extern _Noreturn void nvg_worker_longjmp(void *,int);
struct storage{uint64_t pre;_Alignas(8) unsigned char env[200];uint64_t post;};
static __attribute__((noinline)) void transfer(void *env,int value){nvg_worker_longjmp(env,value);}
static void run(int arg){
    volatile int value=arg;   /* read again after the jump: keep it out of a register setjmp does not restore */
    struct storage s={.pre=0x12345678,.post=0x87654321};
    volatile int marker=0;
    int ret=nvg_worker_setjmp(s.env);
    if(!ret){marker=19;transfer(s.env,value);}
    assert(ret==(value?value:1)&&marker==19);
    assert(s.pre==0x12345678&&s.post==0x87654321);
}
int main(void){run(0);run(73);run(-42);puts("WORKER_JUMP_FIXTURE PASS: same-thread opaque buffer, zero/nonzero returns and canaries");}
