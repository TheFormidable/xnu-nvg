// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de get_attr (native/thread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/thread_bridge.c"

int main(void){
    uint64_t a[7]={ATTR_MAGIC,12345,0,0,0,0,0};size_t s=7;
    assert(get_attr(a,&s)==0&&s==12345);
    a[2]=1;a[3]=99;assert(get_attr(a,&s)==0);
    s=7;a[2]=2;assert(get_attr(a,&s)==22&&s==7);a[2]=0;
    for(int i=4;i<7;i++){a[i]=1;assert(get_attr(a,&s)==95&&s==7);a[i]=0;}
    a[0]=0;assert(get_attr(a,&s)==22&&s==7);
    return 0;
}
