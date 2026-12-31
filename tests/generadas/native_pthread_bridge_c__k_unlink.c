// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de k_unlink (native/pthread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/pthread_bridge.c"

int main(void){
    int o[5];struct node*n[5];for(int i=0;i<5;i++){n[i]=k_take(&kmutex);k_link(&kmutex,i<3?9:10,n[i],&o[i]);}
    k_unlink(&kmutex,9,n[1]);assert(!k_find(&kmutex,9,&o[1])&&k_find(&kmutex,9,&o[0])==n[0]&&k_find(&kmutex,9,&o[2])==n[2]);
    k_unlink(&kmutex,9,n[3]);assert(k_find(&kmutex,10,&o[3])==n[3]&&k_find(&kmutex,9,&o[0])&&k_find(&kmutex,9,&o[2]));
    k_unlink(&kmutex,9,n[2]);assert(!k_find(&kmutex,9,&o[2])&&k_find(&kmutex,9,&o[0])==n[0]);
    k_unlink(&kmutex,9,n[0]);assert(!kmutex.heads[9]);k_unlink(&kmutex,9,n[0]);
    assert(k_find(&kmutex,10,&o[4])==n[4]&&k_find(&kmutex,10,&o[3])==n[3]);
    return 0;}
