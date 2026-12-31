// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de lt_slot (native/nvg_table.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/nvg_table.h"

struct el{int a;uint32_t key;};
int main(void){
    void *t=0;unsigned hw=0;size_t ko=offsetof(struct el,key);
    for(unsigned i=0;i<4;i++){
        assert(lt_slot(&t,&hw,sizeof(struct el),4,ko)==i);assert(hw==i+1);
        ((struct el*)t)[i].key=i+1;
    }
    assert(lt_slot(&t,&hw,sizeof(struct el),4,ko)==4);assert(hw==4);
    ((struct el*)t)[2].key=0;((struct el*)t)[2].a=7;
    assert(lt_slot(&t,&hw,sizeof(struct el),4,ko)==2);assert(hw==4);
    void *u=0;unsigned h2=0;
    assert(lt_slot(&u,&h2,sizeof(struct el),0,ko)==0);assert(h2==0);
    void *v=0;unsigned h3=0;
    assert(lt_slot(&v,&h3,(size_t)1<<62,8,0)==8);assert(!v&&h3==0);
    return 0;
}
