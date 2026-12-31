// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de bucket_of (native/pthread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/pthread_bridge.c"

int main(void){
    uint64_t in[]={0,8,0x1000,0x7ffeefbff5a8ull,0x123456789abcdef0ull,~0ull};unsigned out[]={0,41684,43065,35787,9747,6727};
    for(int i=0;i<6;i++)assert(bucket_of((void*)(uintptr_t)in[i])==out[i]);
    for(uint64_t a=0x5000;a<0x9000;a+=8){assert(bucket_of((void*)a)<BUCKETS);assert(bucket_of((void*)a)==bucket_of((void*)(a+7)));}
    return 0;}
