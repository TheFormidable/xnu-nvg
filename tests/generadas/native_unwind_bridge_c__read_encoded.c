// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de read_encoded (native/unwind_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/unwind_bridge.c"

int main(void){
    uint8_t b[16]={0xfc,0xff,0xff,0xff,1,0,0,0,9,9};const uint8_t *p,*e=b+16;uintptr_t v;
    #define R(enc,end) (p=b,v=0,read_encoded(&p,end,enc,&v))
    assert(R(0x03,b+4)==0&&v==0xfffffffcu&&p==b+4);
    assert(R(0x0b,b+4)==0&&v==(uintptr_t)-4&&p==b+4);
    assert(R(0x04,b+8)==0&&v==0x1fffffffcull&&p==b+8);
    assert(R(0x0c,b+8)==0&&v==0x1fffffffcull&&p==b+8);
    assert(R(0x13,e)==0&&v==0xfffffffcu+(uintptr_t)b);
    assert(R(0x1b,e)==0&&v==(uintptr_t)b-4);
    assert(R(0x03,b+3)==-1&&p==b);assert(R(0x0b,b+3)==-1);assert(R(0x04,b+7)==-1&&p==b);
    assert(R(0x01,e)==-1);assert(R(0x23,e)==-1);assert(R(0x33,e)==-1);
    assert(R(0x83,e)==-1&&p==b);
    return 0;
}
