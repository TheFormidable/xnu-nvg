// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de k_find (native/pthread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/pthread_bridge.c"

int main(void){
    int a,b,c,d;struct node*x=k_take(&kmutex),*y=k_take(&kmutex),*z=k_take(&kmutex);
    assert(!k_find(&kmutex,5,&a));
    k_link(&kmutex,5,x,&a);k_link(&kmutex,5,y,&b);k_link(&kmutex,5,z,&c);
    assert(k_find(&kmutex,5,&a)==x&&k_find(&kmutex,5,&b)==y&&k_find(&kmutex,5,&c)==z);
    assert(!k_find(&kmutex,5,&d)&&!k_find(&kmutex,6,&a));
    return 0;}
