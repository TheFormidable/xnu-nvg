/* Fills vfd's grown tables to their caps (native/nvg_table.h). */
#include "../nvg_table.h"
#include <assert.h>
#include <stdio.h>
struct e {uint32_t handle,owner;uint64_t pad[4];};
static void fill(unsigned cap){
    void *t=NULL;unsigned hw=0;
    unsigned k=lt_slot(&t,&hw,sizeof(struct e),cap,0);
    assert(k==0&&hw==1);
    struct e *v=t;
    for(unsigned i=0;i<cap;i++)v[i].handle=i+1;   /* every slot taken */
    hw=cap;
    assert(lt_slot(&t,&hw,sizeof *v,cap,0)==cap&&hw==cap);
    v[cap/2].handle=0;                            /* one freed: it is the one given back */
    assert(lt_slot(&t,&hw,sizeof *v,cap,0)==cap/2);
    free(t);
}
int main(void){
    void *t=NULL;unsigned hw=0;
    for(unsigned i=0;i<40000;i++){   /* one by one past what NMS holds (30079 allocations) */
        unsigned k=lt_slot(&t,&hw,sizeof(struct e),DISCOVERY_HEAP_EXTRA_MAX,0);
        assert(k==i);((struct e *)t)[k].handle=i+1;
    }
    free(t);
    fill(DISCOVERY_HEAP_EXTRA_MAX);fill(DISCOVERY_SPARSE_BIND_MAX);fill(DISCOVERY_GENERIC_MAX);
    puts("TABLE PASS");
    return 0;
}
