// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de step (native/random_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/random_bridge.c"

int main(void){
    for(int i=0;i<31;i++)state[i]=i*10;
    front=3;rear=0;
    assert(step()==15);assert(state[3]==30&&front==4&&rear==1);
    front=30;rear=30;state[30]=0x80000001u;
    assert(step()==1);assert(state[30]==2&&front==0&&rear==0);
    front=0;rear=1;state[0]=0xffffffffu;state[1]=4;
    assert(step()==1);assert(state[0]==3);
    return 0;
}
