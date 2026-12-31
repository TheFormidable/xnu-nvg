// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de linux_error (native/pthread_bridge.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/pthread_bridge.c"

int main(void){
    int in[]={0,EINVAL,EBUSY,EPERM,EAGAIN,ENOMEM,EDEADLK,ETIMEDOUT,ENOTSUP,EIO,-1},out[]={0,22,16,1,11,12,35,110,95,95,95};
    for(int i=0;i<11;i++)assert(linux_error(in[i])==out[i]);
    return 0;}
