// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de k_take (native/pthread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/pthread_bridge.c"

int main(void){
    struct node*a=k_take(&kmutex),*b=k_take(&kmutex);assert(a==NODE(&kmutex,0)&&b==NODE(&kmutex,1)&&kmutex.hw==2);
    k_give(&kmutex,a);k_give(&kmutex,b);
    assert(k_take(&kmutex)==b&&k_take(&kmutex)==a&&kmutex.free_head==0&&kmutex.hw==2);
    kmutex.hw=LIMIT-1;assert(k_take(&kmutex)==NODE(&kmutex,LIMIT-1)&&kmutex.hw==LIMIT);
    assert(!k_take(&kmutex)&&!k_take(&kmutex)&&kmutex.hw==LIMIT);
    k_give(&kmutex,a);assert(k_take(&kmutex)==a&&!k_take(&kmutex));
    assert(!pthread_mutex_trylock(&alloc_mu));
    return 0;}
