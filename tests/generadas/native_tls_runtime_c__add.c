// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de add (native/tls_runtime.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/tls_runtime.c"

int main(void){
    const char d[8]="abcdefg";
    assert(add(0,d,4,8,8,0)==EINVAL);assert(add(N+1,d,4,8,8,0)==EINVAL);
    assert(add(1,d,0,0,8,0)==EINVAL);assert(add(1,d,4,(size_t)LIMIT+1,8,0)==EINVAL);
    assert(add(1,d,9,8,8,0)==EINVAL);assert(add(1,NULL,1,8,8,0)==EINVAL);
    assert(add(1,d,4,8,0,0)==EINVAL);assert(add(1,d,4,8,3,0)==EINVAL);assert(add(1,d,4,8,(size_t)LIMIT*2,0)==EINVAL);
    assert(total==0);
    assert(add(1,d,4,16,1,0)==0);
    assert(modules[1].memsz==16&&modules[1].filesz==4&&modules[1].align==sizeof(void*)&&!memcmp(modules[1].initial,"abcd",4));
    assert(total==16);
    assert(add(1,d,4,16,8,0)==EBUSY);
    assert(add(2,d,4,8,8,1)==EBUSY);
    assert(add(N,NULL,0,8,64,0)==0&&modules[N].align==64&&!modules[N].initial&&total==24);
    assert(add(3,d,8,8,8,0)==0);
    assert(add(4,NULL,0,LIMIT,8,0)==ENOMEM);
    assert(add(4,NULL,0,LIMIT-total,LIMIT,0)==0&&total==LIMIT);
    assert(add(5,NULL,0,1,8,0)==ENOMEM);
    frozen=1;total=0;
    assert(add(6,d,4,8,8,0)==EBUSY);assert(add(6,d,4,8,8,1)==0);
    return 0;}
